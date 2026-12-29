import json
import pathlib
import subprocess
import sys
import tempfile
import unittest
import runpy

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "scripts/check-horizon-compatibility.py"
BASE = {"minecraft": "26.3", "horizon_revision": "a" * 40,
        "native_hooks": 411, "rust_version": "1.99.1", "target": "x86_64-apple-darwin"}


class CompatibilityReportTest(unittest.TestCase):
    def test_refresh_tracks_both_original_ports_without_erasing_author_candidates(self):
        refresh = runpy.run_path(str(ROOT / "scripts/refresh-modding-report.py"))
        author = {"registry_id": "author_candidate"}
        entries = [{"number": number, "horizon_alternatives": [dict(author)], "source_record": {"original": number}}
                   for number in (2, 50)]
        refresh["sync_local_ports"](entries)
        refresh["sync_local_ports"](entries)
        for entry, ident in zip(entries, ("decoctum_advancement_notices", "decoctum_inventory_care")):
            alternatives = entry["horizon_alternatives"]
            self.assertIn(author, alternatives)
            self.assertEqual(sum(alt.get("native_id") == ident for alt in alternatives), 1)
            self.assertEqual(entry["source_record"], {"original": entry["number"]})

    def run_report(self, manifests, candidate=None, graph=None):
        with tempfile.TemporaryDirectory(dir=ROOT / "tests/horizon") as tmp:
            folder = pathlib.Path(tmp)
            data = {"profile": BASE, "candidate": candidate or BASE,
                    "manifests": {"mods": manifests}, "graph": graph or {"nodes": [], "edges": []}}
            for key, value in data.items():
                (folder / (key + ".json")).write_text(json.dumps(value))
            command = [sys.executable, str(SCRIPT), "--profile", str(folder / "profile.json"),
                       "--candidate", str(folder / "candidate.json"), "--graph", str(folder / "graph.json"),
                       "--manifests", str(folder / "manifests.json")]
            completed = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(completed.returncode, 1, completed.stderr)
            return json.loads(completed.stdout)

    def mod(self, **changes):
        value = {"id": "zoom", "version": "2.0.0", "kind": "native",
                 "game": ">=26.3 <26.4", "horizon_revision": "a" * 40,
                 "native_hooks": ">=1 <=411", "dependencies": {}, "conflicts": {}}
        value.update(changes)
        return value

    def test_matching_metadata_never_certifies_unrun_game(self):
        report = self.run_report([self.mod()])
        self.assertEqual(report["runtime_compatibility"], "unverified")
        self.assertEqual(report["mods"][0]["blockers"], [])
        self.assertIn("needs-rebuild", report["mods"][0]["actions"])
        self.assertIn("runtime-test", report["mods"][0]["actions"])

    def test_engine_revision_change_requires_source_review(self):
        candidate = dict(BASE, horizon_revision="b" * 40)
        result = self.run_report([self.mod()], candidate)["mods"][0]
        self.assertIn("source-review", result["actions"])
        self.assertIn("horizon-revision-mismatch", [x["code"] for x in result["blockers"]])

    def test_future_game_and_hook_downgrade_fail_constraints(self):
        candidate = dict(BASE, minecraft="26.4", native_hooks=0)
        result = self.run_report([self.mod()], candidate)["mods"][0]
        codes = [x["code"] for x in result["blockers"]]
        self.assertIn("game-range-mismatch", codes)
        self.assertIn("native-hooks-mismatch", codes)

    def test_dependencies_are_checked_for_absence_and_version(self):
        a = self.mod(id="first", dependencies={"second": ">=2 <3", "missing": "*"})
        result = self.run_report([a, self.mod(id="second", version="1.9.0")])["mods"][0]
        self.assertEqual({x["code"] for x in result["blockers"]},
                         {"dependency-version-mismatch", "dependency-missing"})

    def test_optional_absent_dependency_is_allowed_but_conflict_blocks(self):
        first = self.mod(id="first", optional_dependencies={"absent": "*"}, conflicts={"second": ">=2"})
        result = self.run_report([first, self.mod(id="second")])["mods"][0]
        self.assertEqual([x["code"] for x in result["blockers"]], ["dependency-conflict"])

    def test_unknown_version_expression_is_review_not_success(self):
        result = self.run_report([self.mod(game="~26.3")])["mods"][0]
        self.assertIn("unsupported-version-range", [x["code"] for x in result["blockers"]])
        self.assertIn("source-review", result["actions"])

    def test_unknown_manifest_metadata_cannot_pass(self):
        result = self.run_report([{"id": "unknown", "version": "1.0", "kind": "native"}])["mods"][0]
        codes = {x["code"] for x in result["blockers"]}
        self.assertIn("game-constraint-missing", codes)
        self.assertIn("native-compatibility-missing", codes)

    def test_java_graph_edges_do_not_become_native_requirements(self):
        graph = {"nodes": [], "edges": [{"from": "java:first", "to": "java:fabric-api",
                  "relation": "requires", "scope": "java-only", "range": "*"}]}
        result = self.run_report([self.mod(id="first")], graph=graph)["mods"][0]
        self.assertEqual(result["blockers"], [])

    def test_native_graph_edges_do_become_requirements(self):
        graph = {"nodes": [], "edges": [{"from": "native:first", "to": "native:base",
                  "relation": "requires", "scope": "native", "range": ">=1"}]}
        result = self.run_report([self.mod(id="first")], graph=graph)["mods"][0]
        self.assertIn("dependency-missing", [x["code"] for x in result["blockers"]])

    def test_duplicate_mod_ids_and_unvalidated_target_are_blocked(self):
        candidate = dict(BASE, target="aarch64-apple-darwin")
        report = self.run_report([self.mod(), self.mod()], candidate)
        codes = {x["code"] for x in report["mods"][0]["blockers"]}
        self.assertIn("duplicate-mod-id", codes)
        self.assertIn("target-changed", codes)

    def test_optional_dependency_present_with_wrong_version_is_blocked(self):
        result = self.run_report([self.mod(id="first", optional_dependencies={"second": ">=3"}),
                                  self.mod(id="second", version="2.0.0")])["mods"][0]
        self.assertIn("dependency-version-mismatch", [x["code"] for x in result["blockers"]])

    def test_content_only_mod_needs_runtime_proof_but_no_native_rebuild(self):
        result = self.run_report([self.mod(kind="content")])["mods"][0]
        self.assertNotIn("needs-rebuild", result["actions"])
        self.assertIn("runtime-test", result["actions"])

    def test_range_disjunction_does_not_hide_unsupported_branch(self):
        result = self.run_report([self.mod(game=["26.3", "~26.3"])])["mods"][0]
        self.assertIn("unsupported-version-range", [x["code"] for x in result["blockers"]])

    def test_report_refuses_to_overwrite_input_profile(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "tests/horizon") as tmp:
            folder = pathlib.Path(tmp)
            profile = folder / "profile.json"
            graph = folder / "graph.json"
            mods = folder / "mods.json"
            original = json.dumps(BASE)
            profile.write_text(original)
            graph.write_text('{"nodes": [], "edges": []}')
            mods.write_text(json.dumps([self.mod()]))
            result = subprocess.run([sys.executable, str(SCRIPT), "--profile", str(profile),
                "--graph", str(graph), "--manifests", str(mods), "--output", str(profile)],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertEqual(profile.read_text(), original)

    def test_graph_recovers_native_pin_and_api_from_inspected_source(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "tests/horizon") as tmp:
            folder = pathlib.Path(tmp)
            mixin = folder / "mixins/zoom"
            mixin.mkdir(parents=True)
            (mixin / "runtime.rs").write_text("// inspected source")
            (mixin / "horizon-mixin.toml").write_text('[mod]\nid = "zoom"\nversion = "2.0.0"\n[compatibility]\nhorizon_revision = "' + "a" * 40 + '"\n')
            (folder / "horizon-native.json").write_text(json.dumps({"game": "26.3", "hooks": 1, "horizon": "a" * 40}))
            matrix = {"entries": [{"number": 99, "name": "Zoomify", "decision": "reuse_native",
                "source_record": {"java": {"slug": "zoomify", "dependencies": {}}},
                "horizon_alternatives": [{"registry_id": "zoom", "source_evidence": {"files": [{"path": str(mixin / "runtime.rs")}]}}]}]}
            (folder / "matrix.json").write_text(json.dumps(matrix))
            result = subprocess.run([sys.executable, str(SCRIPT), "--write-graph", str(folder / "graph.json"),
                "--matrix", str(folder / "matrix.json")], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            graph = json.loads((folder / "graph.json").read_text())
            native = next(x for x in graph["nodes"] if x["id"] == "native:zoom")["manifest"]
            self.assertEqual(native["horizon_revision"], "a" * 40)
            self.assertEqual(native["native_hooks"], 1)
            self.assertEqual(native["game"], "26.3")

    def test_actual_horizon_native_json_field_names_are_accepted(self):
        actual = {"id": "zoom", "version": "2.0.0", "schema": 1,
                  "game": "26.3", "horizon": "a" * 40, "hooks": 1}
        result = self.run_report([actual])["mods"][0]
        self.assertEqual(result["blockers"], [])
        self.assertIn("runtime-test", result["actions"])

    def test_local_native_port_is_not_dropped_without_a_registry_id(self):
        matrix = {"entries": [{"number": 50, "name": "Inventory Management", "decision": "native_port_needed",
            "source_record": {"java": {"slug": "inventory-management"}},
            "horizon_alternatives": [{"native_id": "decoctum_inventory_care", "game": "26.3",
                "source_snapshot": str(ROOT / "native/mods/inventory-care")}]}]}
        with tempfile.TemporaryDirectory(dir=ROOT / "tests/horizon") as tmp:
            folder = pathlib.Path(tmp)
            (folder / "matrix.json").write_text(json.dumps(matrix))
            result = subprocess.run([sys.executable, str(SCRIPT), "--write-graph", str(folder / "graph.json"),
                "--matrix", str(folder / "matrix.json")], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            graph = json.loads((folder / "graph.json").read_text())
            self.assertIn("native:decoctum_inventory_care", [node["id"] for node in graph["nodes"]])

    def test_graph_generation_preserves_original_and_native_roles(self):
        matrix = {"entries": [{"number": 100, "name": "root project 'Prism'",
             "decision": "rust_library_unneeded", "horizon_alternatives": [],
             "source_record": {"java": {"mod_id": "prism", "slug": "prism-lib",
             "selected_release": {"version": "1.1.3"}, "dependencies": {"fabric-api": "*"},
             "source_url": "https://github.com/AHilyard/Prism"}}}]}
        with tempfile.TemporaryDirectory(dir=ROOT / "tests/horizon") as tmp:
            folder = pathlib.Path(tmp)
            (folder / "matrix.json").write_text(json.dumps(matrix))
            result = subprocess.run([sys.executable, str(SCRIPT), "--write-graph", str(folder / "graph.json"),
                  "--matrix", str(folder / "matrix.json")], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            graph = json.loads((folder / "graph.json").read_text())
            self.assertEqual(graph["inventory_count"], 1)
            self.assertIn("java:prism", [x["id"] for x in graph["nodes"]])
            edge = next(x for x in graph["edges"] if x["relation"] == "requires")
            self.assertEqual((edge["scope"], edge["to"]), ("java-only", "java:fabric-api"))


if __name__ == "__main__":
    unittest.main()
