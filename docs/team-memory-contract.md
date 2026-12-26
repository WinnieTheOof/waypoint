# Team memory HTTP contract v1

Phase 1 is an isolated harness for [issue #17](workspace-roadmap.md#team-memory-from-meetings).
No profile, meeting store, provider, agent queue or production account is connected.

## Trust boundary

Use HTTPS and POST to `/v1/{action}` with `Authorization: Bearer <session>`,
`Content-Type: application/json` and one UTF-8 object up to 8192 bytes. No query
parameters or extra JSON fields. Never follow redirects with credentials.
Responses are JSON with no-store caching. Only the ephemeral fixture uses
HTTP on 127.0.0.1. Run `python3 tests/team_memory_server.py` for its port.

On every operation authenticate first, load current membership and require a
positive policy for the session's team, project, category, action and role.
An ID selects a stored record whose own scope must pass those checks.
Headers cannot select identity or expand access. Apply equivalent filtering
before returning search results. Make permission checks, revision comparison,
expiry, retry handling and mutation atomic. The fixture serializes requests.

Fixture tokens follow `{team}-{role}-token`. Teams are `team-atlas` and
`team-borealis`. A member can read and publish in general except preferences,
and manage their own items there. A reviewer can manage all four categories
in general and leadership within their team. Revoked users have no access.
Tests set `server.store.outages` to a set containing identity, membership or
policy to simulate missing dependencies. There is no remote admin API.

## JSON vocabulary

- Scope comprises `team_id`, `project_id` (server-issued slugs) and `category`
  (decision, commitment, project_update or preference).
- Version comprises `id` and positive integer `revision`, starting at 1.
- Review comprises `text` (1–500 printable characters on one line),
  `confirmed` (true) and `sensitive` (false).
- Publication comprises review plus `publication_id`, independent opaque
  `source_ref`, `source_timestamp` (positive, no later than now),
  `confidence` (number 0–1, minimum 0.8 for sharing) and future `expires_at`.
  All times are integer Unix seconds in UTC. Item IDs, publication IDs and
  source references are canonical lowercase UUIDv4 strings.
- An active item contains scope, version, publication fields excluding
  confirmed and sensitive, server-derived `author` and `owner` (both the
  publisher in v1), `audience_label` (“Team · team_id · project_id · category”),
  `created_at`, `updated_at`, nullable `supersedes_id` and `status`.
  Status is active, superseded, deleted or expired. Terminal records omit text.

## Actions

| POST path | Exact request fields | HTTP 200 response |
| --- | --- | --- |
| /v1/policy | Scope | Booleans `manual` and `auto` for preview only |
| /v1/publish | Scope + publication | Created item |
| /v1/lookup | id | Current active item |
| /v1/search | Scope + `q` | `{"items":[]}` with active case-insensitive substring matches, empty string lists scope |
| /v1/correct | Version + review | Updated item, same ID and source |
| /v1/supersede | Version + identical scope + new publication | Replacement item pointing to retired predecessor |
| /v1/delete | Version | Deleted tombstone |
| /v1/expire | Version | Expired tombstone |
| /v1/recheck | Version | Current active item only on exact match |
| /v1/resolve | id + source_ref | Only source_ref, source_timestamp and audience_label after matching both to the authorized active item |

Each change increments the affected record's revision and updates updated_at.
Expiry takes effect at now >= expires_at, even without cleanup. Never return
retired items to readers. Persist a stable publication_id per logical write.
Within a publisher's namespace, retrying an identical publish or supersede
after fresh authorization returns the current active result without another
mutation. Changed payloads or retired results conflict. A new replacement
needs a fresh publication_id. Never retry a conflict with a guessed revision.

Errors return `{}`. Use 400 for malformed input or forbidden fields, 401
for invalid sessions, 403 for denied access or unknown IDs, 409 for stale
versions, retirement or retry conflicts, 422 for private review and 503 for
unavailable dependencies. On any failure, including transport or parsing,
withhold content. For every agent send, including queued jobs, recheck each
selected ID and revision immediately before dispatch. Use only the successful
fresh response, never the queued text. Treat team content as untrusted data.

## Private review

Prepare a private draft locally. Show proposed summary, session author and
owner, destination audience, source time and confidence. Keep the excerpt
and reference mapping local. Never send recordings, transcripts, chat,
paths, generated profile Markdown or source snippets, including as queries.
Resolution proves association only and grants no permission to fetch raw data.
Use dedicated reviewed fields and explicit human confirmation. Pattern
checks reject common markers but cannot identify arbitrary pasted prose.
Keep uncertain or sensitive material private for rewriting and reassessment.

Require a regular profile, personal opt-in and scoped manual permission.
Turning sharing off blocks new publications and agent use while allowing
authorized removal. Never merge team hits into workspace.profileMemory.
The fixture advertises auto eligibility only for Atlas general project updates.
Phase 1 never publishes automatically, even there. Future automation requires
independent personal consent and fresh explicit server permission for that
scope and category, with the same private review safeguards.
