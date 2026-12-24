#include "RestartPolicy.h"

namespace RestartPolicy {
    bool keepJoining(const uint32_t startedMs, const uint32_t now, const bool rejected, const bool onProbation) {
        const uint32_t triedForMs = now - startedMs;
        if (onProbation) return triedForMs < HealthyAfterMs;
        return !rejected && triedForMs < JoinTimeoutMs;
    }

    bool leaveSetupMode(const bool networkSaved, const bool phoneJoined, const uint32_t lastUsedMs, const uint32_t now) {
        return networkSaved && !phoneJoined && now - lastUsedMs >= SetupIdleMs;
    }
}
