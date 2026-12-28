# Read-only connected accounts

Use one `OAuthConnector` per trusted profile directory. Supply the same provider
configuration on reopen. Private mode skips profile I/O and registers no
providers. The browser has no connection UI or bundled client IDs.

## Authorization

After explicit user consent, open the URL from `beginConnect` in the system
browser. Follow [RFC 8252](https://www.rfc-editor.org/rfc/rfc8252#section-7.3)
and [RFC 7636](https://www.rfc-editor.org/rfc/rfc7636#section-4.1).
Each attempt uses independent 32-byte random state and verifier values, an
S256 challenge, and an ephemeral IPv4 loopback port. The listener closes on
the first complete request or after two minutes by default. Only GET
`/callback` with matching state and one nonempty code starts the exchange.
The confirmation page contains no parameters. Wait for `connected` before
showing success. Never log the URL, callback, token response or headers.

| Provider | Only permitted scope |
| --- | --- |
| google-calendar-ro | `https://www.googleapis.com/auth/calendar.readonly` |
| google-mail-ro | `https://www.googleapis.com/auth/gmail.readonly` |
| microsoft-calendar-ro | `Calendars.Read` |
| microsoft-mail-ro | `Mail.Read` |

Built-ins pin HTTPS endpoints. The test-only `loopback` provider accepts one
listed scope and HTTP or HTTPS on 127.0.0.1 or localhost. Reject embedded
credentials, redirects and unexpected returned scopes. Keep provider
configuration under application control.

## Profile data and delivery

`connectors.ini` holds the connector UUID, provider, display label, scopes,
connection time and event revisions. `connector-secrets.ini` holds access and
refresh tokens, absolute expiry and provider binding. Files use owner-only
0600 permissions. Tokens are plaintext and require a protected local profile.
Exclude them from sync, diagnostics and exports. Account status exposes only
display metadata. Errors use fixed operation names.

`poll(id)` refreshes expired credentials and performs a GET. Return an
`events`, `messages`, `items` or `value` array with stable `event_id` or `id`,
a revision or ETag, and a summary or subject. Increasing integer revisions
or changed opaque tags produce `newEventsReady(id, batch)` after persistence.
Every item carries `reviewOnly: true`. Treat summaries as untrusted text.
Any send or modification requires separate approval and a separate capability.

`disconnectAccount` cancels polling and attempts local removal before remote
revocation. On `connectorDisconnected(id)`, consumers must cancel queued work
and clear pending suggestions for that ID. A local cleanup error returns false
and emits `failed`. Remote status arrives separately via `revocationFinished`.
Accepted means HTTP success, unconfirmed includes network failure, and
unavailable means no configured endpoint. For the latter two, direct the
user to the provider's account permissions page. Remote failure never
restores the account.

## Before live use

Register public desktop clients with loopback redirects, verify consent,
granted scopes and refresh policies with opt-in test identities, and review
provider-specific revocation. Complete pagination, Gmail message summary
and revision lookup, provider response normalization and retry handling.
Wire the system browser, profile lifecycle and suggestion cleanup, then
verify removal in the provider console. Automated tests use loopback only.
