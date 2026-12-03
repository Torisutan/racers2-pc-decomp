#!/usr/bin/env python3
"""Tests for the floor-class HINT demotion (hk-stop-floor-class-invention-move-keyword-pass-to-hint).

The keyword pass must only ever produce a labelled HINT; a terminal class may come ONLY from the
structured `floor_class` field. Run:  python tools/test_coverage_dashboard_floor_class.py
"""
import io
import json
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import coverage_dashboard as CD   # noqa: E402

STATUS = os.path.join(HERE, "..", "docs", "evidence", "_audit", "status.json")


class TestFloorClassIsFieldOnly(unittest.TestCase):
    def test_field_value_is_the_class(self):
        row = {"floor_class": "reg-alloc", "match": "whatever prose"}
        self.assertEqual(CD.floor_class(row), "reg-alloc")

    def test_keyword_cannot_produce_a_class(self):
        row = {"match": "pack and pack5 77.8 (a different register allocation), so not a backend q"}
        self.assertEqual(CD.floor_class(row), CD.PROVENANCE_NONE)
        self.assertEqual(CD.floor_class(row, label_inferred=True), CD.PROVENANCE_NONE)

    def test_hint_shape_is_labelled(self):
        row = {"match": "line one\nreg-alloc residual on esi/edi", "notes": ""}
        h = CD.floor_class_hint(row)
        self.assertIsNotNone(h)
        self.assertEqual(h["label"], "HINT")
        self.assertEqual(h["class"], "reg-alloc")
        self.assertEqual(h["keyword"], "reg-alloc")  # first keyword of the class wins
        self.assertEqual(h["source_field"], "match")
        self.assertEqual(h["line"], "reg-alloc residual on esi/edi")

    def test_negation_row_is_hint_never_class(self):
        # 0x00420d30 shape: the prose DENIES the class the keyword pass would invent.
        row = {"match": "Primary divergence class is MEMORY-RESIDENT-RETURN-VALUE plus "
                        "LOCAL-SLOT-TILING, not register allocation."}
        self.assertEqual(CD.floor_class(row), CD.PROVENANCE_NONE)   # no invention
        h = CD.floor_class_hint(row)
        self.assertEqual(h["label"], "HINT")                        # only a labelled lead

    def test_no_hint_without_keywords(self):
        self.assertIsNone(CD.floor_class_hint({"match": "nothing named here", "notes": ""}))

    def test_provenance_field_vs_no_evidence(self):
        self.assertEqual(CD.floor_class_provenance({"floor_class": "x87-fp"}), CD.PROVENANCE_FIELD)
        # curated "unclassified" is a triage verdict = attested by the field
        self.assertEqual(CD.floor_class_provenance({"floor_class": "unclassified"}), CD.PROVENANCE_FIELD)
        self.assertEqual(CD.floor_class_provenance({}), CD.PROVENANCE_NO_EVIDENCE)


class TestLiveRows(unittest.TestCase):
    """Red fixtures from docs/evidence/_audit/floor-class-live-audit-2026-10-18.md."""

    @classmethod
    def setUpClass(cls):
        if not os.path.exists(STATUS):
            raise unittest.SkipTest("status.json not present")
        with io.open(STATUS, encoding="utf-8-sig") as fh:
            st = json.load(fh)
        cls.rows = {str(v.get("pc_addr", k)).lower(): v
                    for k, v in st["functions"].items()}

    def _row(self, addr):
        for k, v in self.rows.items():
            if k.startswith(addr):
                return v
        self.skipTest("%s not in ledger" % addr)

    def test_004d17d0_no_longer_invented(self):
        # pre-fix this returned the CLASS "inferred:reg-alloc" from a back-end aside.
        v = self._row("0x004d17d0")
        self.assertNotIn("inferred", CD.floor_class(v))
        self.assertEqual(CD.floor_class(v), CD.PROVENANCE_NONE)
        h = CD.floor_class_hint(v)
        self.assertIsNotNone(h)              # the aside is still a findable lead...
        self.assertEqual(h["label"], "HINT")  # ...labelled as one
        self.assertNotEqual(CD.floor_class(v), h["class"])

    def test_00420d30_class_stays_curated(self):
        v = self._row("0x00420d30")
        field = (v.get("floor_class") or "").strip()
        # Amended 2026-10-21 (hk-dashboard-publishes-prose-as-a-floor-class). This asserted the field comes
        # through VERBATIM, which was the correct contract when the only failure mode was keyword invention.
        # It turned out to bless a second failure mode: this row's field holds the SENTENCE
        # 'CLEARED 2026-10-20 (was reg-alloc floor)', so the dashboard published a 6,172 B bucket named
        # after that sentence. The intent -- never an invented class, the ledger field is the only source --
        # is unchanged and still asserted; what changed is that a field value must be a taxonomy KEY, and a
        # sentence is now routed to 'class-prose' and named in the report instead of becoming a class.
        want = field if field in CD.FLOOR_CLASS_NAMES else CD.PROVENANCE_PROSE
        self.assertEqual(CD.floor_class(v), want)
        h = CD.floor_class_hint(v)
        if h:
            self.assertEqual(h["label"], "HINT")


class TestFloorClassKeyIsRefused(unittest.TestCase):
    """hk-dashboard-publishes-prose-as-a-floor-class (2026-10-21).

    A `floor_class` value is a CLASS KEY, not a note. Until this arm existed the field was published
    verbatim, so two REIMPLEMENTED rows minted a bucket literally named
    'CLEARED 2026-10-20 (was reg-alloc floor)' carrying 6,172 B -- the 4th-largest floor bucket in the
    published output and unnameable by any query -- while a 2,014 B reg-alloc SYNONYM was credited to a
    string of its own, under-reporting reg-alloc. The dashboard now refuses a key outside the taxonomy
    and routes it to 'class-prose'. These tests hold BOTH directions: prose must be refused, and a real
    class must pass through untouched (the synonym must NOT be restealed into reg-alloc by the refusal,
    because naming its real class is a measurement, not a string operation)."""

    PROSE_CLEARED = "CLEARED 2026-10-20 (was reg-alloc floor)"
    PROSE_SYNONYM = "register/stack-slot allocation [MEASURED: base==sp5, pack not helping]"

    def test_prose_value_is_refused_not_published(self):
        for prose in (self.PROSE_CLEARED, self.PROSE_SYNONYM):
            row = {"floor_class": prose}
            self.assertEqual(CD.floor_class(row), CD.PROVENANCE_PROSE, prose)
            self.assertEqual(CD.floor_class_rejected(row), prose)

    def test_refused_value_is_traceable(self):
        # A refusal that loses the original string cannot be fixed, only admired.
        self.assertEqual(CD.floor_class_rejected({"floor_class": self.PROSE_CLEARED}),
                         self.PROSE_CLEARED)

    def test_class_prose_is_not_collapsed_into_unclassified(self):
        # 'unclassified' means something specific and separately tested: a curated field that says
        # unclassified, or no field at all. Prose is a THIRD statement and must not inflate it.
        self.assertNotEqual(CD.PROVENANCE_PROSE, CD.PROVENANCE_NONE)
        self.assertEqual(CD.floor_class({"floor_class": self.PROSE_CLEARED}), CD.PROVENANCE_PROSE)
        self.assertEqual(CD.floor_class({"floor_class": "unclassified"}), CD.PROVENANCE_NONE)
        self.assertEqual(CD.floor_class({}), CD.PROVENANCE_NONE)
        self.assertIsNone(CD.floor_class_rejected({"floor_class": "unclassified"}))
        self.assertIsNone(CD.floor_class_rejected({}))

    def test_real_class_keys_still_pass_through_untouched(self):
        for name, _kws in CD.FLOOR_CLASSES:
            self.assertEqual(CD.floor_class({"floor_class": name}), name)
            self.assertIsNone(CD.floor_class_rejected({"floor_class": name}))
        self.assertIn(CD.PROVENANCE_PROSE, CD.FLOOR_CLASS_NAMES)

    def test_live_ledger_publishes_no_sentence_bucket(self):
        """Corpus guard: no REIMPLEMENTED row may publish a bucket outside the taxonomy. This is the
        arm that fails when someone types a sentence into floor_class tomorrow."""
        with io.open(STATUS, encoding="utf-8") as fh:
            rows = json.load(fh)["functions"]
        offenders = {}
        for addr, row in rows.items():
            if row.get("state") != CD.FLOOR_STATE:
                continue
            cls = CD.floor_class(row)
            if cls not in CD.FLOOR_CLASS_NAMES:
                offenders[addr] = cls
        self.assertEqual(offenders, {}, "published class outside the taxonomy: %r" % offenders)
        prose = sorted(a for a, r in rows.items()
                       if r.get("state") == CD.FLOOR_STATE and CD.floor_class_rejected(r))
        # 3 rows as measured 2026-10-21. They are ROUTED, not deleted: if this count grows, prose was
        # added; if it drops to 0 the rows were measured and reclassed, and this line should be updated.
        self.assertEqual(prose, ["0x00420d30", "0x004827c0", "0x004ce7a0"])


if __name__ == "__main__":
    unittest.main()

