# Operate sessions

[Issue #15](https://github.com/WinnieTheOof/waypoint/issues/15) reported high Antigravity startup time between browser steps. Waypoint now tries to keep the provider process and conversation open for the duration of a regular Operate task. Each delegated browser worker gets its own process. An Auto request that chooses Operate starts its reusable session at the first page inspection after routing.

Every step includes a fresh browser snapshot. A provider can remember earlier snapshots in that task. Waypoint still reviews proposed actions against the current page and permissions. Provider processes do not execute Waypoint browser actions. After a response, the CLI can remain open while the user reviews the proposal. Closing the task, changing task or chat, changing model or reasoning effort, cancellation, failure, and two minutes of inactivity end reuse. An expired session restarts on the next step with the current snapshot and task trace. Ordinary chat, research, planning, summaries and private windows keep their existing one-request behavior.

## Provider compatibility

| CLI | How Waypoint waits for a complete turn |
| --- | --- |
| [Antigravity](https://antigravity.google/docs/cli/headless/) | Sends a user event on stdin and reads the matching stream’s result event. Progress updates remain visible. |
| [Claude Code](https://code.claude.com/docs/en/cli-reference) | Uses streaming JSON for both input and output, with a structured result and session persistence disabled. |
| [Codex](https://developers.openai.com/codex/app-server/) | Starts an ephemeral read-only app-server thread over stdio. Matches completed messages and usage by thread and turn ID. |
| [Gemini CLI](https://github.com/google-gemini/gemini-cli/blob/main/docs/cli/acp-mode.md) | Starts an [ACP session](https://agentclientprotocol.com/protocol/prompt-turn), collects its text chunks and waits for the prompt to end. |

**Codex with a local configuration.** If `~/.codex/config.toml` exists, Waypoint asks the app server to ignore that file by default. Some versions only support this option in `codex exec`. They fall back to a separate process per step. If you trust your local Codex settings, open **Choose your AI provider**, select Codex, check **Reuse Codex with my local configuration** and confirm **Use provider**. This permits the app server to load local settings, including custom instructions and integrations, for this profile. The choice is off by default and does not apply to private windows.

Codex and Gemini can fall back to their existing one-shot invocation if the initial handshake fails before sending the prompt. After dispatch, a failure is reported without replaying the prompt or changing providers. If a CLI version lacks streaming support, launch Waypoint with `WAYPOINT_DISABLE_WARM_SESSIONS=1` to use one process per request.

## Timing check for a later desktop pass

1. Launch Waypoint with `WAYPOINT_SESSION_TIMING=1`. This diagnostic prints the provider identifier, new or reused session and elapsed milliseconds, or a startup fallback. It does not print prompts, URLs, replies or account data.
2. On a disposable test page, use Operate to fill two ordinary fields and read back a result. Verify the first turn says `session=new` and later turns say `session=reused`. The timer measures CLI work and excludes time spent reviewing a proposed step.
3. Stop during approval and start another task in the same chat. Check that the first turn is new. Pause longer than two minutes before approving a subsequent step and verify the session restarts. Confirm private windows use the one-shot path.
4. Repeat with each installed and signed-in tool. Record the version, model, effort, startup time, later turn times, and token counts when reported. Compare similar tasks with reuse disabled. Provider-side caching, response time and usage reporting vary.

The offline fixture in `tests/operate_provider.py` records process IDs and turn counts using synthetic prompts. These checks cover process reuse and message handling. Real provider latency and billing require separate measurement.

## Opt-in synthetic form

The `liveOperateForm` test asks each selected CLI to propose two field edits and a completion step. It simulates each edit locally without visiting a website or submitting a form. Live requests use the signed-in account and can consume plan usage. The test skips every provider by default.

After building on Linux, this example measures Codex alone.

```sh
WAYPOINT_LIVE_FORM=codex WAYPOINT_SESSION_TIMING=1 build/multi_provider_tests liveOperateForm:codex
```

To test several providers, list their IDs separated by commas in `WAYPOINT_LIVE_FORM` and omit the row suffix. Each step reports elapsed milliseconds and cached input tokens when available.

### Apple silicon on 21 December 2026

| CLI | First step | Second | Done | Observation |
| --- | ---: | ---: | ---: | --- |
| Codex 0.179.0 | 6.42 s | 6.68 s | 6.11 s | One-shot fallback with the default local configuration policy. Zero cached input reported. |
| Antigravity 1.5.32 | 11.96 s | 6.61 s | 5.86 s | Reused the process. Reported 0, 10,443 and 17,064 cached input tokens. |
| Claude Code 2.1.63 | 119.88 s | — | — | Timed out. With reuse disabled it also timed out in 119.53 s. The CLI reported a signed-in account. |

One run per configuration cannot establish a typical speedup. Gemini was omitted. The interactive approval, cancellation and private-window checks remain open.
