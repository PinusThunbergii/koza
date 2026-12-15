# Koza contributor instructions

Use public specifications and reviewed interface notes. Keep vendor sources, firmware dumps and private research out of this repository and its build. Mark simulated values and report hardware results separately.

Read ARCHITECTURE.md before changing layer boundaries. Keep C17 logic independent of MMIO. Use explicit units, fixed storage and bounded interrupt work. Avoid logging, allocation or blocking in audio and interrupt paths.

Run ./tools/check.sh after source changes. Report what ran, what was simulated and what still needs hardware. Do not treat the simulator ELF as a device download. Hardware tests are separate from CI.
