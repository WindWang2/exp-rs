# src/verify — compat forwarding layer of the verification core (ADR 0218).
#
# The verifier authority that used to be compiled here (ADR 0172's engine,
# types, packs, levels, locale, render, projections, status and digest
# wrapper) moved to src/verification and compiles into sicnu_verification —
# ONE compiled verification core. This directory keeps the forwarding headers
# (each is a single #include of its src/verification counterpart) and the
# sicnu_verifier compat link target, so build scripts and tests that name
# them keep working unchanged. New code includes "verification/<name>.h" and
# links sicnu_verification.
#
# sicnu_verifier carries no sources: it is an INTERFACE library, which is why
# cmake/modules.json lists it under excluded_targets (like exprs_sdk).
# sicnu_verification is defined later in the root add_subdirectory order; a
# plain-name link is resolved by CMake at generate time.

add_library( sicnu_verifier INTERFACE )
target_link_libraries( sicnu_verifier INTERFACE sicnu_verification )
