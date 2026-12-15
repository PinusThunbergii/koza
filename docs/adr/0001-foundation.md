# 0001 — Independent platform and two test targets

Accepted 2026-12-16.

Koza targets BES3005 with KZ T1 as the first board. Implementation uses reviewed hardware facts and public documentation. SDK headers, libraries and private images are excluded. This is the agreed hybrid A/B research model.

Build shared logic as C17 for native Clang and ARM GCC. Start with static allocation and event processing. Use assembly for entry and exception vectors. Keep Renode tests on the host and omit flashing from CI. A model pass covers control flow and memory layout only. Native sanitizers do not instrument the ARM image.

The first milestone is a RAM-resident headset. USB and codec experiments are independent. Retain the factory installation until independent recovery has been demonstrated. Licensing and publication remain open.
