"""Opt-in face recognition, all on this box. A match only suggests whose profile to open: the PIN is still needed for everything."""
from __future__ import annotations

from pathlib import Path

import numpy as np

SURE, LEAD = 0.45, 0.08  # how alike two faces must be, and how far ahead of the next person. SFace's authors use 0.363.


def best(face: list[float], people: dict[int, list[float]]) -> int | None:
    def norm(v):
        a = np.asarray(v, dtype=float)
        n = np.linalg.norm(a)
        return a / n if n else a

    f = norm(face)
    scores = sorted(((float(f @ norm(p)), i) for i, p in people.items()), reverse=True)
    if not scores or scores[0][0] < SURE or (len(scores) > 1 and scores[0][0] - scores[1][0] < LEAD):
        return None
    return scores[0][1]


class FaceReader:
    """Turns a camera picture into 128 numbers with OpenCV's YuNet and SFace models. The picture itself is never saved."""

    def __init__(self, models: Path):
        import cv2

        self._cv = cv2
        self._find = cv2.FaceDetectorYN.create(str(models / "face_detection_yunet_2023mar.onnx"), "", (320, 320), 0.9)
        self._read = cv2.FaceRecognizerSF.create(str(models / "face_recognition_sface_2021dec.onnx"), "")

    def numbers(self, jpeg: bytes) -> list[float] | None:
        img = self._cv.imdecode(np.frombuffer(jpeg, np.uint8), self._cv.IMREAD_COLOR)
        if img is None:
            return None
        self._find.setInputSize((img.shape[1], img.shape[0]))
        _, faces = self._find.detect(img)
        if faces is None or len(faces) != 1:  # nobody, or a crowd
            return None
        return self._read.feature(self._read.alignCrop(img, faces[0])).flatten().astype(float).tolist()


class DemoFaces:
    def numbers(self, jpeg: bytes) -> list[float] | None:
        rng = np.random.default_rng(len(jpeg))
        return rng.normal(size=128).tolist()
