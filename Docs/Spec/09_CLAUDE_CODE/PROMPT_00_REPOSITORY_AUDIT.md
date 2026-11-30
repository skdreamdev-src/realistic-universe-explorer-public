# Prompt 00 — Repository and Environment Audit

Read `CLAUDE.md` and the design package before acting.

You are starting work on Realistic Universe Explorer. Your first task is an audit only. Do not create or modify project source files yet.

1. Inspect the repository, current branch/status, and existing project structure.
2. Identify Unreal Engine version from project files and installed environment where possible. Do not guess.
3. Identify compiler/toolchain, IDE/build tools, target platforms, and available test infrastructure.
4. Identify Blender installation/version and whether background Python execution is available.
5. Identify existing plugins, third-party dependencies, assets, licenses, and generated files.
6. Determine whether this is an existing project or a new repository.
7. Compare actual state against this package's architecture and requirements.
8. List risks, unknowns, blockers, and decisions requiring user input.
9. Propose a first vertical slice and precise file-level implementation plan.
10. Update no files except a clearly labeled audit report if the user approves creating it.

Output:
- Environment summary
- Repository map
- Existing functionality
- Specification gaps
- Version/API risks
- Proposed milestone plan
- Questions that block implementation

Stop and wait for approval before major changes, installing tools, downloading assets, deleting files, or changing project configuration.
