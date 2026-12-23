"""A local claim is never sufficient. Trust keys must be enrolled by a reviewer."""
from hashlib import sha256
import json
from pathlib import Path

BANNER_SHA256 = "6a9b9761b786d093aec0b78b0dc3705342b2f2f6b7ef42f88c3663bc900c18ce"
REVIEW = Path(__file__).resolve().parents[1] / "translations/human_review.json"
TRUST = Path(__file__).resolve().parents[1] / "translations/review_keys.json"


def approved(strings: bytes, identity: bytes) -> bool:
    if not REVIEW.is_file() or not TRUST.is_file():
        return False
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
        from cryptography.exceptions import InvalidSignature
        record = json.loads(REVIEW.read_bytes())
        keys = json.loads(TRUST.read_bytes())
        reviewer = record["reviewer"]
        if not isinstance(reviewer, str) or not reviewer.strip():
            return False
        payload = {"reviewer": reviewer, "scope": "full_human_review",
                   "strings_sha256": sha256(strings).hexdigest(),
                   "identity_sha256": sha256(identity).hexdigest()}
        if record["payload"] != payload:
            return False
        key = Ed25519PublicKey.from_public_bytes(bytes.fromhex(keys[reviewer]))
        canonical = json.dumps(payload, sort_keys=True, separators=(",", ":")).encode()
        try:
            key.verify(bytes.fromhex(record["signature"]), canonical)
        except InvalidSignature:
            return False
        return True
    except (OSError, ImportError, KeyError, TypeError, ValueError):
        return False
