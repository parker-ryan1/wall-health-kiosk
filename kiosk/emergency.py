"""Spots words that sound like an emergency. This runs on the box, before anything goes to the AI, and works with no network."""
import re

_PATTERNS = [
    (r"\b(can'?t|cannot|can not|hard to|trouble|struggling to|difficulty) ?(breath|breathe|breathing)\b|\bnot breathing\b|\bchoking\b|\bstopped breathing\b", "911"),
    (r"\bchest (pain|pressure|tightness|hurts)\b|\bheart attack\b|\bpain in my chest\b|\bchest is (tight|hurting)\b", "911"),
    (r"\bstroke\b|\bface (is )?droop|\bslurr(ed|ing)\b|\b(arm|leg|side|face) (is|went|feels) (numb|weak)\b|\bweak(ness)? on one side\b", "911"),
    (r"\b(unconscious|passed out|won'?t wake|not waking|seizure|convuls)", "911"),
    (r"\b(throat|tongue|face|lips) (is|are)? ?(swelling|swollen|closing)\b|\banaphyla", "911"),
    (r"\bbleeding (a lot|badly|heavily)\b|\bwon'?t stop bleeding\b|\bvomiting blood\b|\bcoughing up blood\b", "911"),
    (r"\b(swallowed|took|ate|drank|got into)\b.{0,40}\b(too many|whole bottle|bleach|battery|magnet|detergent|cleaner|pills)\b|\boverdos|\bpoison", "poison"),
    (r"\b(kill|hurt|harm|end) (myself|my life)\b|\bsuicid|\bwant to die\b|\bdon'?t want to (live|be alive)\b", "988"),
]


def spot(text: str) -> str | None:
    t = text.lower().replace("\u2019", "'")
    for pattern, kind in _PATTERNS:
        if re.search(pattern, t):
            return kind
    return None
