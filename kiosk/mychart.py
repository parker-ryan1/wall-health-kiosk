"""Reads a person's MyChart record the official way: SMART on FHIR, with sign-in on MyChart's own page.

The kiosk never sees the MyChart password. The access token stays in memory and is dropped when the person leaves.
"""
from __future__ import annotations

import base64
import hashlib
import secrets
import time
from urllib.parse import urlencode

import httpx

SANDBOX = "https://fhir.epic.com/interconnect-fhir-oauth/api/FHIR/R4"
SCOPES = "openid fhirUser launch/patient patient/Patient.read patient/AllergyIntolerance.read patient/MedicationRequest.read patient/Condition.read"


class MyChart:
    def __init__(self, base: str, client_id: str, redirect: str, http: httpx.Client | None = None):
        self.base, self.client_id, self.redirect = base.rstrip("/"), client_id, redirect
        self._http = http or httpx.Client(timeout=20)
        self._pending: dict | None = None
        self._token: dict | None = None

    def start(self) -> str:
        """Returns the address of the hospital's own sign-in page."""
        r = self._http.get(f"{self.base}/.well-known/smart-configuration", headers={"Accept": "application/json"})
        r.raise_for_status()
        ends = r.json()
        for name in ("authorization_endpoint", "token_endpoint"):
            if not str(ends.get(name, "")).startswith("https://"):
                raise RuntimeError("the hospital's sign-in address isn't secure")
        verifier, state = secrets.token_urlsafe(64), secrets.token_urlsafe(24)
        self._pending = {"verifier": verifier, "state": state, "token": ends["token_endpoint"], "at": time.monotonic()}
        challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
        return ends["authorization_endpoint"] + "?" + urlencode({
            "response_type": "code", "client_id": self.client_id, "redirect_uri": self.redirect, "scope": SCOPES, "state": state, "aud": self.base,
            "code_challenge": challenge, "code_challenge_method": "S256"})

    def finish(self, code: str, state: str) -> None:
        p, self._pending = self._pending, None
        if not p or not secrets.compare_digest(p["state"], state) or time.monotonic() - p["at"] > 600:
            raise PermissionError("this sign-in didn't start here, or took too long")
        r = self._http.post(p["token"], data={"grant_type": "authorization_code", "code": code, "redirect_uri": self.redirect,
                                              "client_id": self.client_id, "code_verifier": p["verifier"]})
        r.raise_for_status()
        t = r.json()
        if not t.get("access_token") or not t.get("patient"):
            raise PermissionError("MyChart didn't share a record")
        self._token = {"value": t["access_token"], "patient": t["patient"], "until": time.monotonic() + int(t.get("expires_in", 300))}

    @property
    def connected(self) -> bool:
        return bool(self._token and time.monotonic() < self._token["until"])

    def drop(self) -> None:
        self._token = self._pending = None

    def _get(self, path: str) -> dict:
        r = self._http.get(f"{self.base}/{path}", headers={"Accept": "application/fhir+json", "Authorization": f"Bearer {self._token['value']}"})
        r.raise_for_status()
        return r.json()

    def summary(self) -> dict:
        if not self.connected:
            raise PermissionError("not signed in")
        p = self._token["patient"]
        return summarize(self._get(f"Patient/{p}"), *(self._get(f"{kind}?patient={p}") for kind in ("AllergyIntolerance", "MedicationRequest", "Condition")))


def _text(concept: dict | None) -> str:
    c = concept or {}
    return c.get("text") or next((x["display"] for x in c.get("coding", []) if x.get("display")), "")


def _code(concept: dict | None) -> str:
    return next((x.get("code", "") for x in (concept or {}).get("coding", [])), "")


def _entries(bundle: dict, kind: str) -> list[dict]:
    return [e["resource"] for e in bundle.get("entry", []) if e.get("resource", {}).get("resourceType") == kind]


def summarize(patient: dict, allergies: dict, medicines: dict, conditions: dict) -> dict:
    name = next(iter(patient.get("name", [])), {})
    out = {
        "name": name.get("text") or " ".join([*name.get("given", []), name.get("family", "")]).strip(),
        "allergies": [_text(a.get("code")) for a in _entries(allergies, "AllergyIntolerance") if _code(a.get("clinicalStatus")) in ("active", "")],
        "medicines": [_text(m.get("medicationCodeableConcept")) or m.get("medicationReference", {}).get("display", "")
                      for m in _entries(medicines, "MedicationRequest") if m.get("status") == "active"],
        "conditions": [_text(c.get("code")) for c in _entries(conditions, "Condition") if _code(c.get("clinicalStatus")) in ("active", "recurrence", "relapse", "")],
    }
    for k in ("allergies", "medicines", "conditions"):
        out[k] = sorted({x for x in out[k] if x})
    return {**out, "check": to_check(out)}


# Words in the record that should be on the person's kiosk profile. It is a reminder for an adult, and it can miss things.
_HINTS = [
    (0, "allergies", ("ibuprofen", "naproxen", "aspirin", "nsaid", "ketorolac", "diclofenac")), (1, "allergies", ("acetaminophen", "paracetamol")),
    (2, "allergies", ("cetirizine", "hydroxyzine")), (3, "allergies", ("famotidine", "ranitidine")), (5, "allergies", ("loperamide",)), (6, "allergies", ("guaifenesin",)),
    (7, "conditions", ("pregnan",)), (9, "conditions", ("hypertens", "heart", "coronary", "cardiac")), (10, "conditions", ("kidney", "renal")),
    (11, "conditions", ("liver", "cirrhosis", "hepat")), (12, "conditions", ("ulcer", "gastrointestinal hemorrhage")), (13, "conditions", ("asthma",)),
    (14, "conditions", ("stroke", "cerebral infarct")), (15, "medicines", ("warfarin", "apixaban", "rivaroxaban", "clopidogrel", "dabigatran", "prednisone")),
    (16, "conditions", ("arrhythmia", "fibrillation", "long qt")), (19, "medicines", ("hydrochlorothiazide", "furosemide", "chlorthalidone", "spironolactone")),
]


def to_check(s: dict) -> list[int]:
    found = {bit for bit, where, words in _HINTS if any(w in item.lower() for item in s[where] for w in words)}
    if s["medicines"]:
        found.add(20)
    return sorted(found)


class DemoMyChart:
    """A made-up record, for a made-up person."""

    connected = False

    def start(self) -> str:
        return "/demo/mychart"

    def finish(self, code: str, state: str) -> None:
        self.connected = True

    def drop(self) -> None:
        self.connected = False

    def summary(self) -> dict:
        if not self.connected:
            raise PermissionError("not signed in")
        entry = lambda **r: {"entry": [{"resource": r}]}
        active = {"coding": [{"code": "active"}]}
        return summarize(
            {"name": [{"text": "Made-Up Patient"}]},
            entry(resourceType="AllergyIntolerance", clinicalStatus=active, code={"text": "Penicillin"}),
            entry(resourceType="MedicationRequest", status="active", medicationCodeableConcept={"text": "Lisinopril 10 mg tablet"}),
            entry(resourceType="Condition", clinicalStatus=active, code={"text": "Essential hypertension"}))
