# Prompt 05 — Release Readiness Audit

Perform a release-readiness audit; do not hide failures or mark incomplete requirements as done.

1. Map every P0/P1 requirement to implementation and test evidence.
2. Run clean builds for supported configurations.
3. Run all unit and automation tests.
4. Run Blender asset validation and Unreal content validation.
5. Test launch, navigation, selection, time controls, search, save/load.
6. Profile representative scale bands and record hardware/settings.
7. Check data provenance, licenses, generated asset manifests, and third-party notices.
8. Inspect logs for warnings, missing assets, invalid data, and runtime errors.
9. List known defects, unsupported scenarios, and performance limitations.
10. Produce release notes and a prioritized remediation plan.

Do not package or publish a release unless the user explicitly approves it.
