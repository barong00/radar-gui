#include "core/Types.h"

namespace radar {

const char* toString(Identity id) {
    switch (id) {
        case Identity::Unknown: return "Unknown";
        case Identity::Friend:  return "Friend";
        case Identity::Neutral: return "Neutral";
        case Identity::Hostile: return "Hostile";
    }
    return "?";
}

}  // namespace radar
