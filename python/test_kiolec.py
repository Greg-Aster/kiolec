"""Unit tests for the zero-dependency Python ctypes KLC2 wrapper."""

from __future__ import annotations

import array
import json
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import kiolec  # noqa: E402


class TestKiolecPython(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        fixture_path = HERE.parent / "fixtures" / "kiolec-v2-vectors.json"
        cls.fixture = json.loads(fixture_path.read_text(encoding="utf-8"))

    def test_golden_vectors(self) -> None:
        self.assertEqual(self.fixture["version"], 2)
        self.assertEqual(len(self.fixture["vectors"]), 8)

        for vec in self.fixture["vectors"]:
            hdr_in = vec["header"]
            pkt = kiolec.encode(
                vec["text"],
                flags=hdr_in["flags"],
                root_midi_q2=hdr_in["root_midi_q2"],
                tempo_scale_q6=hdr_in["tempo_scale_q6"],
                warmth_tilt_q7=hdr_in["warmth_tilt_q7"],
                expressive_state=hdr_in["expressive_state"],
                tract_scale_q6=hdr_in["tract_scale_q6"],
            )
            self.assertEqual(pkt.hex(), vec["expected_packet_hex"], vec["name"])
            self.assertEqual(kiolec.encode_base64(pkt), vec["expected_packet_base64"], vec["name"])

            text, hdr = kiolec.decode(pkt)
            self.assertEqual(text, vec["text"])
            self.assertEqual(hdr.cell_count, vec["expected_cell_count"])
            self.assertEqual(kiolec.duration_ms(pkt), vec["expected_duration_ms"])

            pcm = kiolec.synthesize_pcm(pkt)
            samples = array.array("h")
            samples.frombytes(pcm)
            if sys.byteorder != "little":
                samples.byteswap()
            self.assertEqual(len(samples), vec["expected_pcm_samples"])
            peak = max((abs(s) for s in samples), default=0)
            self.assertLessEqual(abs(peak - vec["expected_pcm_peak_abs"]), 1)

    def test_inspect_and_synthesize_wav(self) -> None:
        pkt = kiolec.encode("Hey there!", voice="oliver", face="curious")
        info = kiolec.inspect(pkt.hex())
        self.assertEqual(info["text"], "Hey there!")
        self.assertEqual(info["header"]["face_preset"], "curious")
        self.assertGreater(info["compression_ratio"], 500.0)

        wav_from_pkt = kiolec.synthesize_wav(pkt)
        wav_from_text = kiolec.synthesize_wav("Hey there!", voice="oliver", face="curious")
        self.assertEqual(wav_from_pkt[:4], b"RIFF")
        self.assertEqual(wav_from_pkt[8:12], b"WAVE")
        self.assertEqual(wav_from_pkt, wav_from_text)


if __name__ == "__main__":
    unittest.main()
