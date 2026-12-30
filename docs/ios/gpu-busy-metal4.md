# GPU busy measurement with Metal 4

Branch: `codex/gpu-busy-metal4`. Isolated checkout: `/Users/anis/Documents/perso/Mast-ios-gpu-busy`.

## Change

The previous observer set `gpuBusyPercent` to null for the rest of the session after any Metal 4 submission. The app now attaches an `MTL4CommitOptions` feedback handler and records `GPUStartTime` / `GPUEndTime` from `MTL4CommitFeedback`, using the same interval union as legacy Metal command buffers. Both API timestamps are host times in seconds, compatible with the existing one-second observation window.

Both Metal 4 commit entry points are covered. The no-options entry point uses the original options entry point while measurement is enabled. A thread-local nesting guard prevents delegated entry points from attaching a second observer. Existing options and engine handlers are preserved, and reusing options does not accumulate measurement handlers. Already-installed callbacks ignore execution intervals while observation is disabled. GPU execution starting before the observation period is excluded.

The interval ring is bounded at 4,096 entries (64 KiB). If a recent interval is overwritten, the percentage is unavailable until the affected window expires, rather than silently undercounting. `gpuObservationSaturated` reports this condition. Invalid and errored feedback is excluded. No GPU waits, counters, extra command buffers or GPU resources are added to the production measurement path.

The value measures the union of **observed completed workload execution spans** during the preceding second. It is not global GPU utilization or shader occupancy; spans can include waits and stalls, and in-flight work has not yet contributed feedback. Overlapping spans are counted once. No recent valid feedback, disabled observation, unobserved Metal 4 entry points or a saturated recent window still produce null.

## Validation on the Mac only

Run `tests/ios/test-gpu-statistics.sh` from this checkout. This script never discovers, connects to, installs on, or launches anything on an iOS device or simulator.

- Regression tests pass: overlapping and duplicate spans, mixed legacy/Metal 4 observations, invalid timestamps, expired samples, options reuse, preserving engine handlers, observation reset/disable, ring saturation and recovery, and nested commit delegation.
- `Statistics.m` and `main.m` compile to arm64 iOS objects with the iOS 27.3 SDK, deployment target iOS 17.4, warnings treated as errors.
- Real Mac Metal 4 smoke test passes: a 1 MiB GPU buffer fill completes with valid feedback, verified output bytes and a numeric positive `gpuBusyPercent`. One observed execution took approximately 0.031 ms; this is an API correctness check, not a performance benchmark.
- `tools/dev check` passes. The checkout required read-only copies of the existing generated `probe.txt` and `probe32.txt` tables to run this check.
- `tools/dev build quick` stops because this isolated checkout has no signing configuration; `tools/dev test --changed` consequently stops because no application package is built. No signing configuration was copied or changed.

No game, sustained workload or iPhone validation was performed. The active test checkout, its settings and its installed application remain untouched. This branch starts from the committed Mast revision `6509dba`; unrelated uncommitted changes in other checkouts are not included. Integration and eventual iPhone validation remain separate steps.

## API references

Apple Metal SDK public declarations and documentation: `MTL4CommitFeedback.h` and `MTL4CommandQueue.h` (`MTL4CommitOptions/addFeedbackHandler:`, `MTL4CommandQueue/commit:count:options:`). No Windows core API changes.
