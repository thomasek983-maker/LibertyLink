# Local driver donor lifetime: observational boundary

The existing Windows passenger-target guard improves rejection of stale named
claims; it is **not** a proof of continuous engine allocation lifetime. This
review applies to the actual `EntityPoolReader` and `DriverSeatPublisher`
implemented in the project, not to an inferred GTA allocator. Source basis:
Jiříček's [Issue #3 review](https://github.com/thomasek983-maker/LibertyLink/issues/3#issuecomment-8173382723),
public `283cc3b7e46172dccd05bf6a556e096a3e32c558` and this private candidate.

- A complete pool cut establishes current membership and layout. Its unchanged
  check compares header, used counter, and slot bytes at two observations.
- Driver seat publisher rotates its serial on **observed** handle/kind/capacity
  changes or an observed no-driver gap. Its serial does not independently
  witness an engine allocation/free event.
- The synthetic `native_entity_pool_test.cpp` counterexample advances a
  hypothetical nonzero 7-bit generation cycle through 127 unobserved free and
  allocation events. The final address, flags, model/kind and seat capacity
  match the initial observation. Both cuts and the LLV2 serial remain equal.
  A control with a visible generation change or an observed no-driver gap
  changes the serial. This proves an indistinguishability limit **only**; it
  does not establish that the real game can wrap generations at that rate or
  even uses that precise sequence.

## Fail-closed acceptance boundary

Same-frame read-only driver, seat, and complete current-pool observations are
useful to reject mismatches. They cannot establish a previous allocation's
identity through an unobserved interval. A stale donor serial, apparent matching
model, pool/object address or same numeric handle is not sufficient authority
for a new irreversible cross-frame mutation. A strict lifetime proof requires
an independently audited engine reference with non-reusable lifetime identity,
or a complete synchronous allocation/free observer tied to the exact executable,
with invalidation on observer gaps or pool replacement. Neither is currently
established. Do not infer native addresses, relax existing guards or claim
complete lifetime/paired gameplay verification based on this fixture.

No production protocol, renderer, native calls, flags, or activation changes
are made by this documentation and offline test.
