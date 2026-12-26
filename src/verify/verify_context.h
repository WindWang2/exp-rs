// src/verify/verify_context.h — compat forwarding header (ADR 0218).
//
// The verification core lives in src/verification (target
// sicnu_verification). src/verify keeps forwarding headers and the
// sicnu_verifier compat link target, so existing consumers compile
// unchanged. Include "verification/verify_context.h" directly in new code.
#pragma once

#include "verification/verify_context.h"
