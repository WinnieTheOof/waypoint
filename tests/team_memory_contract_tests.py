import http.client
import json
import threading
import unittest
import uuid

from team_memory_server import server

MEMBER = "team-atlas-member-token"
REVIEWER = "team-atlas-reviewer-token"
OTHER = "team-borealis-reviewer-token"
SCOPE = dict(team_id="team-atlas", project_id="general", category="decision")


def draft(**changes):
    data = dict(SCOPE, publication_id=str(uuid.uuid4()), source_ref=str(uuid.uuid4()),
                text="Ship in June", source_timestamp=900, expires_at=1100,
                confidence=.9, confirmed=True, sensitive=False)
    return {**data, **changes}


class Contract(unittest.TestCase):
    def setUp(self):
        fixture = server()
        self.port = fixture.server_port
        self.store = fixture.store
        self.store.clock = lambda: 1000
        worker = threading.Thread(target=fixture.serve_forever, args=(.01,))
        worker.start()
        self.addCleanup(fixture.server_close)
        self.addCleanup(worker.join)
        self.addCleanup(fixture.shutdown)
        self.data = draft()
        self.item = self.call("publish", self.data)
        self.version = dict(id=self.item["id"], revision=1)

    def call(self, action, data, status=200, token=MEMBER):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=3)
        try:
            headers = {"Content-Type": "application/json", "X-Team-Id": "team-atlas"}
            if token:
                headers["Authorization"] = "Bearer " + token
            conn.request("POST", "/v1/" + action, json.dumps(data), headers)
            response = conn.getresponse()
            result = json.load(response)
            self.assertEqual(response.status, status, action)
            if status != 200:
                self.assertEqual(result, {})
            return result
        finally:
            conn.close()

    def operations(self, item, data):
        version = dict(id=item["id"], revision=1)
        scope = {k: item[k] for k in SCOPE}
        return {
            "publish": data, "policy": scope, "search": dict(scope, q=""),
            "lookup": dict(id=item["id"]),
            "resolve": dict(id=item["id"], source_ref=item["source_ref"]),
            "correct": dict(version, confirmed=True, sensitive=False, text="Updated"),
            "delete": version, "expire": version, "recheck": version,
            "supersede": dict(draft(**scope), **version),
        }

    def test_isolation_and_forgery(self):
        for action, body in self.operations(self.item, self.data).items():
            self.call(action, body, 403, OTHER)
            self.call(action, body, 403, "team-atlas-revoked-token")
            self.call(action + "?team_id=team-atlas", body, 400, OTHER)
            if "team_id" not in body:
                self.call(action, dict(body, team_id="team-borealis"), 400, OTHER)
        self.assertEqual(self.call("recheck", self.version), self.item)
        other = self.call("publish", dict(self.data, team_id="team-borealis"), token=OTHER)
        self.assertNotEqual(other["id"], self.item["id"])
        self.call("lookup", {"id": other["id"]}, 403)
        self.assertEqual(self.call("search", dict(SCOPE, q=""))["items"], [self.item])

    def test_role_project_and_category(self):
        for change in (dict(project_id="leadership"), dict(category="preference")):
            data = draft(**change)
            item = self.call("publish", data, token=REVIEWER)
            for action, body in self.operations(item, data).items():
                self.call(action, body, 403)
        item = self.call("publish", draft(), token=REVIEWER)
        for action, body in self.operations(item, self.data).items():
            if action in ("correct", "delete", "expire", "supersede"):
                self.call(action, body, 403)
        self.call("supersede", dict(draft(category="commitment"), **self.version), 403)

    def test_outages_and_invalid_sessions(self):
        for action, body in self.operations(self.item, self.data).items():
            for token in ("", "invented"):
                self.call(action, body, 401, token)
            for store in ("identity", "membership", "policy"):
                self.store.outages = {store}
                self.call(action, body, 503)
                self.store.outages.clear()
        del self.store.policy[tuple(SCOPE.values())]
        for action, body in self.operations(self.item, self.data).items():
            self.call(action, body, 403)

    def test_action_revocation(self):
        actions = self.store.policy[tuple(SCOPE.values())]["actions"]
        self.assertEqual(self.call("search", dict(SCOPE, q=""))["items"], [self.item])
        for action, body in self.operations(self.item, self.data).items():
            actions.remove(action)
            self.call(action, body, 403)
            actions.add(action)

    def test_retry_and_queued_send(self):
        self.assertEqual(self.call("publish", self.data), self.item)
        self.call("publish", dict(self.data, text="Changed"), 409)
        self.assertEqual(self.call("search", dict(SCOPE, q="JUNE"))["items"], [self.item])
        self.store.policy[tuple(SCOPE.values())]["manual"] = False
        self.call("publish", self.data, 403)
        self.store.policy[tuple(SCOPE.values())]["manual"] = True
        del self.store.members[self.item["author"]]
        self.call("recheck", self.version, 403)
        self.call("publish", self.data, 403)
        self.call("publish", draft(), 403)

    def test_revision_and_replacement(self):
        edit = dict(self.version, text="Ship in July", confirmed=True, sensitive=False)
        self.assertEqual(self.call("correct", edit, token=REVIEWER)["revision"], 2)
        self.call("correct", edit, 409)
        for action in ("recheck", "expire", "delete"):
            self.call(action, self.version, 409)
        request = dict(draft(), **self.version)
        self.call("supersede", request, 409)
        request["revision"] = 2
        replacement = self.call("supersede", request)
        self.assertEqual(replacement["supersedes_id"], self.item["id"])
        self.assertEqual(self.call("supersede", request), replacement)
        self.call("recheck", dict(self.version, revision=3), 409)
        self.assertEqual(self.call("search", dict(SCOPE, q=""))["items"], [replacement])

    def test_source_and_retirement(self):
        for action in ("delete", "expire", "clock"):
            data = draft()
            item = self.call("publish", data)
            version = dict(id=item["id"], revision=1)
            ref = dict(id=item["id"], source_ref=item["source_ref"])
            self.call("resolve", dict(ref, source_ref=self.item["source_ref"]), 403)
            self.assertNotIn("text", self.call("resolve", ref))
            if action == "clock":
                self.store.clock = lambda: 1100
            else:
                self.assertNotIn("text", self.call(action, version))
            self.call("recheck", version, 409)
            self.call("resolve", ref, 409)
            self.call("publish", data, 409)
        self.assertEqual(self.call("search", dict(SCOPE, q=""))["items"], [])

    def test_privacy_and_review(self):
        for key in ("audio", "transcript", "chat", "excerpt", "path", "waypoint-context.md",
                    "owner", "author", "auto"):
            self.call("publish", draft(**{key: "raw"}), 400)
        for value in ("/tmp/foo", "C:\\foo", "audio: bytes", "chat: hello", "transcript",
                      "# Waypoint workspace", "Generated by Waypoint", "waypoint-context.md", "data:base64", "first\nsecond", "A"*60):
            self.call("publish", draft(text=value), 400)
            self.call("correct", dict(self.version, text=value, sensitive=False, confirmed=True), 400)
            self.call("search", dict(SCOPE, q=value), 400)
        self.call("publish", draft(source_ref="/tmp/path"), 400)
        for change in (dict(confidence=.79), dict(sensitive=True), dict(text="Secret plan")):
            self.call("publish", draft(**change), 422)
        self.call("publish", draft(confirmed=False), 403)
        self.assertFalse(self.call("policy", SCOPE)["auto"])
        scope = dict(SCOPE, category="project_update")
        self.assertTrue(self.call("policy", scope)["auto"])
        self.call("publish", draft(**scope, confirmed=False), 403)
        self.assertFalse(self.call("policy", dict(scope, team_id="team-borealis"), token=OTHER)["auto"])
