# Waypoint — agent instructions

## Objective
Develop Waypoint, a cross-platform browser (with Linux as the primary shipping target and an Apple silicon macOS preview on the single unified codebase, `main` once consolidated), toward Strawberry feature parity. Use `README.md`, `docs/setup.md` and `docs/feature-matrix.md` as the starting point. Verify the current code and existing task lists before assuming a feature is missing or finished. Preserve existing functionality and the project's architecture (C++17, Qt 6.9+, Qt Quick and Qt WebEngine unless the current repository specifies otherwise).

## Development environment
- Linux and macOS now live on the single unified codebase (`main` once consolidated).
- The always-on development host is an ARM64 Mac using Colima, Docker and Rex. Codex and Antigravity run on macOS, not inside the build container.
- The Linux target is x86-64. The existing Docker container is `waypoint-build`, created from `waypoint-builder` (Arch Linux, amd64).
- The host repository is mounted at `/src` read-only. Edit source files on the host. The incremental build directory is `/home/builder/build` inside the container.
- On the Mac, use the Docker commands below for Linux verification. Do not install Linux build dependencies on macOS, attempt a native macOS build as a substitute for Linux verification, or recreate the working container without a concrete reason and approval.
- On a native Linux machine, use the project's documented native build instructions instead. In hosted CI, follow the existing workflow.

## Build and test
From the host, run:

```sh
docker exec waypoint-build cmake -S /src -B /home/builder/build -G Ninja
docker exec waypoint-build cmake --build /home/builder/build --parallel 2
docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure
```

If the container is stopped, check `colima status` and `docker ps -a`; start the existing container with `docker start waypoint-build` if appropriate. If the optional `justfile` is installed, `just verify` runs all three commands. Do not run overlapping builds or tests in the shared build directory. Reuse incremental build outputs. Group closely related changes before building, while verifying each completed task before marking it done.

For native Apple silicon macOS verification on the unified codebase, configure and test against the local arm64 Qt 6.11.3 kit (`<repo>/build/mac-tools/6.11.3/macos`, or build the `.app` bundle with `bin/mac-preview`):

```sh
cmake -S <repo> -B <repo>/build/macos -G Ninja -DCMAKE_PREFIX_PATH=<repo>/build/mac-tools/6.11.3/macos
cmake --build <repo>/build/macos --parallel 4
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material ctest --test-dir <repo>/build/macos --output-on-failure -E '^waypoint_portal_test$'
```

Fix failures rather than hiding them. Distinguish application failures from emulation, graphics, sandbox, or environment issues. Do not silently disable tests or weaken security to make checks pass. Use existing GitHub Actions for native Linux verification, batching pushes to avoid unnecessary runner usage. Graphical behavior, desktop integration and hardware acceleration still require manual testing on the ThinkPad. Never claim these tests were performed if they were not.

## Agent coordination
- Assign a director when using multiple agents. The director owns task prioritization, the shared checklist, integration and reporting.
- Explicitly assign each worker a model when the platform supports it. Use inexpensive capable models for exploration, documentation, routine tests and simple changes; mid-tier models for normal implementation; premium models only for genuinely difficult debugging, architecture or review. Do not default all workers to the most expensive model. In Antigravity, prefer Hydrogen for routine work and Neon for ordinary implementation where available; reserve Carbon, Sonnet and Opus for escalation. Use analogous tiers in Codex based on available models.
- Default to at most two active implementation workers. Additional workers should have a concrete, independent task. Avoid duplicate exploration and overlapping edits.
- Prefer independent Git branches/worktrees for concurrent implementation. The existing container mounts only the primary checkout; worktrees need their own correctly mounted build environment and independent build directories. Do not claim to verify a worktree using the primary checkout's build. Serialize integration/builds if no separate environment is available.
- If a worker reaches a usage limit, preserve its edits and checkpoint its task. Reassign to an available capable model when supported; otherwise leave a resumable task. Do not assume quota resets automatically resume work.
- Use the included subscription allowance as authorized. Do not buy credits, enable paid overages, or consume paid compute without explicit approval.

## Persistent handoff and progress
Use the existing project roadmap/checklist as the source of truth; maintain `DEVELOPMENT_LOG.md` at the repository root for recent handoffs. Create it if absent. Do not duplicate the whole feature matrix in the log.

At session start, inspect the current branch, `git status`, relevant recent commits, feature matrix, and the latest handoff. Preserve uncommitted changes and determine what another agent is actively working on. Select a meaningful unfinished task.

After every completed task or substantial checkpoint, update the checklist as appropriate and record in the log:
- Date, agent/model (if known), task and branch; commit hash if committed.
- What actually changed and the relevant files.
- Exact build/test commands and results; distinguish not run, passed and failed.
- Outstanding issues, manual testing needed and the next concrete task.

Keep entries concise. Update continuously, not only at session end. Before a planned stop, also leave a checkpoint of unfinished work. Never mark a task complete on the basis of an agent's report alone: inspect the change and verify with relevant tests. If verification is impossible, label it accordingly. When reporting to the user, summarize completed changes, checks, remaining work and blockers.

## Git and safety
- Check the active branch and existing work before editing; preserve the user's changes. Use a dedicated development branch and small coherent commits when appropriate. Do not reset, force-push, overwrite others' work or merge into the default branch without approval.
- Push only when authorized by the user or an already approved repository workflow. Verify the target branch. Do not publish private code or credentials.
- Do not expose host secrets, mount the whole home directory, add privileged container access, or disable security boundaries to work around failures without explicit approval.
- Do not change unrelated host settings, restart the Mac, stop other running agents or delete build state without a concrete reason and approval.
- Prefer useful, tested progress to unnecessary token consumption. Continue autonomously within the current task and authorized allowance; pause only for genuine blockers, required decisions or exhausted capacity.
