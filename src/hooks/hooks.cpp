#include "hooks.h"
#include "../core/hook.h"
#include "../core/logger.h"

namespace hooks::wgl        { bool install(); void remove(); }
namespace hooks::createmove { bool install(); void remove(); }
namespace hooks::prediction { bool install(); void remove(); }
namespace hooks::chams      { bool install(); void remove(); }
namespace hooks::thirdperson{ bool install(); void remove(); }
namespace hooks::removals   { bool install(); void remove(); }
namespace hooks::banmsg     { bool install(); void remove(); }

namespace hooks {

bool install() {
    bool ok = true;
    ok &= wgl::install();
    ok &= createmove::install();
    // Bunlar opsiyonel: başarısız olsalar bile diğer hook'lar çalışsın.
    prediction::install();
    chams::install();
    thirdperson::install();
    removals::install();
    banmsg::install();
    core::log::info("hooks installed: %s", ok ? "ok" : "partial");
    return ok;
}

void remove() {
    banmsg::remove();
    removals::remove();
    thirdperson::remove();
    chams::remove();
    createmove::remove();
    prediction::remove();
    wgl::remove();
}

}
