# 0002 — Vendor SDK on the private bench only

Accepted 2026-12-18. Refines [0001](0001-foundation.md).

## Context

Two days went into experiments that a register description in a public
vendor SDK snapshot for a related BES codec could have shortened. One
example is the codec's hardware sidetone. The SDK is kept with the
private research material, outside this repository.

## Decision

The bench may read and build against the SDK for diagnostics and test
images. Nothing from the SDK enters this repository or its build: no
headers, sources, libraries or copied tables. Koza code keeps its own
register definitions. A register fact may enter Koza once it has been
checked on T1 and described in [hardware.md](../hardware.md). The note
records what was measured, not what the SDK claims.

## Consequences

- Faster bring-up. An SDK hint costs one bench run instead of a search
  through the register space.
- An SDK-derived assumption stays a hypothesis in the docs until T1
  confirms it.
- The repository remains buildable from a clean checkout with public
  tools.

## Amendment 2026-12-18: bench research

The owner approved the same rule for register facts the bench learned
by other means, including values that first came from studying the
factory firmware. Such a fact enters [hardware.md](../hardware.md) as an
interface note: address, value, order, timing and the T1 run that
confirmed it, with its origin named. Koza code is then written from the
note. Bench code, SDK code, listings and dumps are never copied.
