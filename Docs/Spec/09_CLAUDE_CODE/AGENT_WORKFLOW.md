# Claude Code Agent Workflow

## Recommended loop

Plan → inspect → implement one vertical slice → build/test → inspect evidence → document → request next approval.

## Task template

- Goal:
- Requirements:
- In scope:
- Out of scope:
- Files likely affected:
- Dependencies:
- Acceptance criteria:
- Tests:
- Risks:
- Approval needed:

## Stop conditions

Stop and ask the user if:
- project/engine version is ambiguous and affects implementation
- a required plugin or dependency is missing
- a destructive change is proposed
- a license or data provenance question is unresolved
- the implementation would change architectural boundaries
- a build failure is caused by environment setup outside the task
- scope or performance expectations cannot be met with current constraints

## Evidence format

For each milestone, report:
- files created/changed
- commands executed
- build result
- tests executed and results
- Blender script/export results if applicable
- screenshots or preview paths if generated
- known limitations
- updated requirement IDs
- next recommended task
