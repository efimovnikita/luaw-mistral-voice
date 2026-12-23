# Use a session-scoped shuffle bag over gender-partitioned Voice Pools for Callsign Binding

Status: accepted

In `callsign_pool` mode, each newly heard aircraft callsign is bound to a randomly drawn, unused Mistral Voice from the `male` or `female` Voice Pool matching the Game Slot passed by the game (`george`/`michael`/`bill_boerst` -> `male`; `eve`/`mary`/`jane` -> `female`), and remains sticky for the session. We accept a lower cross-session disk cache hit rate compared to deterministic callsign hashing in order to guarantee fresh voice variety across sessions, prevent active aircraft from colliding on the same voice while unused voices remain, and preserve the game's original gender assignment.

## Considered Options

- **Deterministic hash (`hash(callsign) % pool.size()`)**: Maximizes cross-session disk cache reuse, but causes birthday-paradox collisions between active aircraft and locks callsigns to the same voice across sessions.
- **Single flat Voice Pool**: Simpler UI configuration, but ignores the gender of the Game Slot assigned by *Line Up and Wait*.
