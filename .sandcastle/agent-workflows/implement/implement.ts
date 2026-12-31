import * as path from "node:path";
import * as sandcastle from "@ai-hero/sandcastle";
import { noSandbox } from "@ai-hero/sandcastle/sandboxes/no-sandbox";
import { claudeAgent, COMMIT_IDLE_TIMEOUT_SECONDS } from "../shared/common";

// The agent edits files and commits them itself, so the repo's pre-commit
// hook runs on its work and it has to fix whatever the hook rejects. It does
// not push or open the PR, and it holds no GitHub token to do either — the
// workflow steps after this one do, where you can read them.
await sandcastle.run({
  name: "implement",
  agent: claudeAgent(),
  sandbox: noSandbox(),
  logging: { type: "stdout" },
  idleTimeoutSeconds: COMMIT_IDLE_TIMEOUT_SECONDS,
  promptFile: path.join(import.meta.dirname, "prompt.md"),
});
