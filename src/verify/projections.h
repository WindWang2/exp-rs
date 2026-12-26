// src/verify/projections.h — compat forwarding header (ADR 0218).
//
// The verification core lives in src/verification (target
// sicnu_verification). src/verify keeps forwarding headers and the
// sicnu_verifier compat link target, so existing consumers compile
// unchanged. Include "verification/projections.h" directly in new code.
#pragma once

#include "verification/projections.h"
