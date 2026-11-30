/// @module SystemModule

#include "doctest.h"
#include "core/system/SystemModule.h"
#include "platform/BootCount.h"
#include "core/util/JsonSink.h"
#include "core/module/StateDocument.h"

#include <cstring>
#include <string>

namespace {
// Stand-in wired-by-code child that counts the lifecycle callbacks a real fixed System child (Tasks, I2cBus) receives.
class CountingChild : public mm::MoonModule {
public:
    uint32_t setupCalls = 0, tick20msCalls = 0, tick1sCalls = 0;
    void setup() override { setupCalls++; }
    void tick20ms() MM_NONBLOCKING override { tick20msCalls++; }
    void tick1s() MM_NONBLOCKING override { tick1sCalls++; }
};
} // namespace

/// The derived name is "MM-" plus the last two MAC bytes in hex, pinned by shape since the desktop MAC is a per-install identity.
bool looksLikeMacName(const char* name) {
    uint8_t mac[6] = {};
    mm::platform::getMacAddress(mac);
    char expect[8] = {};
    std::snprintf(expect, sizeof(expect), "MM-%02X%02X", mac[4], mac[5]);
    return std::strcmp(name, expect) == 0;
}

// The auto-generated device name is "MM-" plus the last two MAC bytes (see looksLikeMacName).
TEST_CASE("SystemModule MAC-to-deviceName") {
    // Desktop platform returns MAC DE:AD:BE:EF:CA:FE deviceName follows the MAC, whatever this install's stored identity is
    mm::SystemModule sys;
    sys.setup();
    CHECK(looksLikeMacName(sys.deviceName()));
}

// One function names a board in the app and in MoonBase, so a board's access point carries the name MoonLight shows.
TEST_CASE("defaultDeviceName: MM- and the last two MAC bytes, and nothing past a short buffer") {
    const uint8_t mac[6] = {0x10, 0x00, 0x3B, 0xDB, 0x96, 0x00};
    char name[16];
    mm::defaultDeviceName(mac, name, sizeof(name));
    CHECK(std::strcmp(name, "MM-9600") == 0);
    char tiny[4] = {'x', 'x', 'x', 'x'};
    mm::defaultDeviceName(mac, tiny, sizeof(tiny));
    CHECK(tiny[0] == 0);
}

TEST_CASE("defaultDeviceName takes a product's brand in place of MM, and nothing past a short buffer") {
    const uint8_t mac[6] = {0x10, 0x00, 0x3B, 0xDB, 0x82, 0x00};
    char name[24];
    mm::defaultDeviceName(mac, name, sizeof(name), "NEBULITE");
    CHECK(std::strcmp(name, "NEBULITE-8200") == 0);
    char tight[13] = {'x'};
    mm::defaultDeviceName(mac, tight, sizeof(tight), "NEBULITE");
    CHECK(tight[0] == 0);
}

TEST_CASE("An unnamed NEBULITE board, or one still carrying MoonLight's MM- default, is NEBULITE- and its MAC digits") {
    uint8_t mac[6] = {};
    mm::platform::getMacAddress(mac);
    char product[24], generic[24];
    mm::defaultDeviceName(mac, product, sizeof(product), "NEBULITE");
    mm::defaultDeviceName(mac, generic, sizeof(generic));
    mm::SystemModule unnamed;
    unnamed.setDefaultNamePrefix("NEBULITE");
    unnamed.setup();
    CHECK(std::strcmp(unnamed.deviceName(), product) == 0);
    mm::SystemModule saved;
    saved.setDefaultNamePrefix("NEBULITE");
    saved.setDefaultDeviceName(generic);   // what an earlier build saved for this board
    saved.setup();
    CHECK(std::strcmp(saved.deviceName(), product) == 0);
    mm::SystemModule named;
    named.setDefaultNamePrefix("NEBULITE");
    named.setDefaultDeviceName("Stage-left");
    named.setup();
    CHECK(std::strcmp(named.deviceName(), "Stage-left") == 0);
}

// deviceName is bound as a Text control to the MAC-derived default (see looksLikeMacName).
TEST_CASE("SystemModule deviceName control") {
    mm::SystemModule sys;
    sys.setup();
    sys.defineControls();

    bool found = false;
    for (uint8_t i = 0; i < sys.controls().count(); i++) {
        if (std::strcmp(sys.controls()[i].name, "deviceName") == 0) {
            CHECK(sys.controls()[i].type == mm::ControlType::Text);
            CHECK(looksLikeMacName(static_cast<char*>(sys.controls()[i].ptr)));
            found = true;
        }
    }
    CHECK(found);
}

namespace {
// Overwrite SystemModule's deviceName buffer through its bound control pointer, the same buffer the persistence overlay and an /api/control write target. Lets a test seed an invalid name and then drive the module's sanitisation.
void writeDeviceName(mm::SystemModule& sys, const char* value) {
    for (uint8_t i = 0; i < sys.controls().count(); i++) {
        if (std::strcmp(sys.controls()[i].name, "deviceName") == 0) {
            char* buf = static_cast<char*>(sys.controls()[i].ptr);
            std::strncpy(buf, value, 23);
            buf[23] = 0;
            return;
        }
    }
    // No `deviceName` control found, a setup regression. Fail loudly rather than silently no-op, which would let the calling test "pass" against a stale buffer.
    REQUIRE_MESSAGE(false, "writeDeviceName: no 'deviceName' control on SystemModule");
}
} // namespace

// deviceName is the single network identity, so SystemModule keeps it a valid hostname. A live edit to an invalid value ("My Room!") is coerced on the next tick1s tick (mm::sanitizeHostname), the same path mDNS/AP/DHCP read, so they never see spaces.
TEST_CASE("SystemModule sanitises a live deviceName edit") {
    mm::SystemModule sys;
    sys.setup();
    sys.defineControls();
    writeDeviceName(sys, "My Living Room!");
    sys.tick1s();                                   // the tick that coerces it
    CHECK(std::strcmp(sys.deviceName(), "My-Living-Room") == 0);
}

// An all-invalid name collapses to empty after sanitising; the MAC fallback then fills it, so deviceName is never empty (mDNS/AP/DHCP always have a name to register).
TEST_CASE("SystemModule falls back to the MAC name when deviceName is all-invalid") {
    mm::SystemModule sys;
    sys.setup();
    sys.defineControls();
    writeDeviceName(sys, "!@#$");
    sys.tick1s();
    CHECK(looksLikeMacName(sys.deviceName()));   // the MAC-derived fallback
}

// An already-valid name is left untouched (idempotent), a normal user name survives.
TEST_CASE("SystemModule leaves a valid deviceName unchanged") {
    mm::SystemModule sys;
    sys.setup();
    sys.defineControls();
    writeDeviceName(sys, "Bench-S3");
    sys.tick1s();
    CHECK(std::strcmp(sys.deviceName(), "Bench-S3") == 0);
}

// (firmware identity controls, version / build / firmware, moved to FirmwareUpdateModule; see test/unit/core/unit_FirmwareUpdateModule.cpp.)

// The `bootReason` control is populated from platform::resetReason; on desktop it reports "OK".
TEST_CASE("SystemModule bootReason control populated") {
    // The UI uses bootReason to style the reboot button's crashed state, see ui-spec.md.
    mm::SystemModule sys;
    sys.setup();
    sys.defineControls();

    bool found = false;
    for (uint8_t i = 0; i < sys.controls().count(); i++) {
        if (std::strcmp(sys.controls()[i].name, "bootReason") == 0) {
            CHECK(sys.controls()[i].type == mm::ControlType::ReadOnly);
            const char* val = static_cast<const char*>(sys.controls()[i].ptr);
            CHECK(val != nullptr);
            CHECK(val[0] != '\0');  // non-empty
            // Desktop stub always reports "OK"
            CHECK(std::strcmp(val, "OK") == 0);
            found = true;
        }
    }
    CHECK(found);
}

// System is fixed infrastructure: its children (Tasks, I2cBus) are wired by code, and user-added modules live under the Services container.
TEST_CASE("SystemModule accepts no user-added children") {
    mm::SystemModule sys;
    CHECK(std::strcmp(sys.acceptsChildRoles(), "") == 0);
}

// SystemModule's setup() and tick1s() chain to MoonModule's base, so a wired-by-code child (Tasks, I2cBus) still initializes and polls; tick20ms() is not overridden.
TEST_CASE("SystemModule propagates lifecycle to a wired-by-code child") {
    mm::SystemModule sys;
    CountingChild child;
    sys.addChild(&child);

    sys.setup();
    CHECK(child.setupCalls == 1);   // setup() chained to base

    sys.tick1s();
    CHECK(child.tick1sCalls == 1);  // tick1s() chained to base

    sys.tick20ms();
    CHECK(child.tick20msCalls == 1); // base default (not overridden) propagates
}

// roleName maps the Service enum to its lowercase API string.
TEST_CASE("Service role name") {
    CHECK(std::strcmp(mm::roleName(mm::ModuleRole::Service), "service") == 0);
}

// The persisted `firmware` text must not outlive the image that wrote it: the compile-time constant wins on every write of the control, so MoonBase never offers the wrong flash layout.
TEST_CASE("SystemModule: a persisted firmware name is overwritten by the compile-time one") {
    mm::SystemModule m;
    m.defineControls();
    // The same access the deviceName test uses: the control's bound pointer IS the module's buffer.
    char* text = nullptr;
    for (uint8_t i = 0; i < m.controls().count(); i++)
        if (std::strcmp(m.controls()[i].name, "firmware") == 0) text = static_cast<char*>(m.controls()[i].ptr);
    REQUIRE(text != nullptr);
    // Simulate the config load writing a stale variant, then the change notification it triggers.
    std::snprintf(text, 32, "%s", "some-other-variant");
    m.onControlChanged("firmware");
    CHECK(std::string(text) == mm::kFirmwareName);
}

// A button that cannot be undone tells the UI to ask for a second press, and an ordinary one does not.
TEST_CASE("the factory reset button asks for a second press, and safe mode says why it started") {
    struct Record { ~Record() { mm::platform::setTestBootRecord({}); } } guard;
    const auto find = [](mm::SystemModule& sys, const char* name) -> const mm::ControlDescriptor* {
        for (uint8_t i = 0; i < sys.controls().count(); i++)
            if (std::strcmp(sys.controls()[i].name, name) == 0) return &sys.controls()[i];
        return nullptr;
    };
    mm::SystemModule normal;
    normal.defineControls();
    const mm::ControlDescriptor* reset = find(normal, "factory reset");
    REQUIRE(reset != nullptr);
    char buf[64] = {};
    mm::JsonSink sink(buf, sizeof(buf));
    mm::writeControlMetadata(sink, *reset);
    CHECK(std::string(buf) == ",\"confirm\":true");

    CHECK(find(normal, "restart") == nullptr);   // outside safe mode the top bar restarts
    CHECK(find(normal, "safeModeCause") == nullptr);

    mm::platform::setTestBootRecord({0, 2});
    mm::SystemModule safe;
    safe.defineControls();
    safe.setup();
    REQUIRE(safe.status() != nullptr);
    CHECK(std::string(safe.status()).find("Safe mode after 2 failed boots") != std::string::npos);
    CHECK(find(safe, "restart") != nullptr);
    CHECK(std::string(safe.readText("safeModeCause", "")) == "crash");   // the host's reset reason is no power loss
}

// A supply that gives out reads as a brownout, or as a power-on when it cuts the chip off entirely, and the draw the failed boot reached places the limit.
TEST_CASE("a supply that gave out limits the current to 80 % of its draw, and none when the LEDs drew little") {
    const auto power = mm::diagnoseSafeMode("POWERON", 1450);
    CHECK(power.power);
    CHECK(power.drawMa == 1450);
    CHECK(mm::diagnoseSafeMode("BROWNOUT", 3000).power);
    CHECK_FALSE(mm::diagnoseSafeMode("PANIC", 1450).power);
    CHECK_FALSE(mm::diagnoseSafeMode(nullptr, 1450).power);
    CHECK(mm::supplyLimit(1450) == 1150);   // 1160 down to a 50 mA step
    CHECK(mm::supplyLimit(3000) == 2400);
    CHECK(mm::supplyLimit(120) == 0);       // the LEDs are not what overloads the supply
    CHECK(mm::supplyLimit(0) == 0);
}

// Nobody has to act: a weak supply means dimmer lights, never dark ones.
TEST_CASE("two supply failures in a row keep the LEDs on under a saved current limit instead of safe mode") {
    struct Record { ~Record() { mm::platform::setTestBootRecord({}); } } guard;
    mm::platform::setTestBootRecord({0, 2, false, 1450});
    CHECK(mm::MoonModule::powerLimit() == 1150);
    CHECK_FALSE(mm::MoonModule::safeMode());
    mm::SystemModule sys;
    sys.defineControls();
    sys.setup();
    REQUIRE(sys.status() != nullptr);
    CHECK(std::string(sys.status()).find("maxCurrent is now 1150 mA") != std::string::npos);
    CHECK(std::string(sys.readText("safeModeCause", "")).empty());

    mm::platform::setTestBootRecord({0, 2, false, 150});   // too little draw for a limit to help
    CHECK(mm::MoonModule::powerLimit() == 0);
    CHECK(mm::MoonModule::safeMode());
    mm::platform::setTestBootRecord({0, 1, false, 1450});  // one failure may be someone unplugging
    CHECK(mm::MoonModule::powerLimit() == 0);
}

// A brownout is the chip's own word that the supply sagged, so the LEDs it browned out under need no second try.
TEST_CASE("one brownout under the LEDs limits the current at once, whenever it comes") {
    struct Record { ~Record() { mm::platform::setTestBootRecord({}); } } guard;
    mm::platform::setTestBootRecord({0, 1, false, 2000, true});
    CHECK(mm::MoonModule::powerLimit() == 1600);
    CHECK_FALSE(mm::MoonModule::safeMode());
    mm::SystemModule sys;
    sys.defineControls();
    sys.setup();
    REQUIRE(sys.status() != nullptr);
    CHECK(std::string(sys.status()).find("at about 2000 mA of LEDs, so maxCurrent is now 1600 mA") != std::string::npos);
}

// A board tooling never named reports an empty deviceModel, and a state document read from it must apply back.
TEST_CASE("SystemModule accepts back the unset deviceModel a fresh board reports") {
    CHECK(mm::SystemModule::validateDeviceModel(""));
    CHECK(mm::SystemModule::validateDeviceModel("LOLIN D32"));
    CHECK_FALSE(mm::SystemModule::validateDeviceModel("bad\x01"));
    CHECK_FALSE(mm::SystemModule::validateDeviceModel("12345678901234567890123456789012"));   // 32 chars
}



TEST_CASE("SystemModule physical diameter is explicit persisted metadata with no model-based default") {
    mm::SystemModule system;
    system.setName("System"); system.setTypeName("SystemModule");
    system.setDefaultDeviceModel("HELIO 1"); system.defineControls();
    const mm::ControlDescriptor* diameter = nullptr;
    for (uint8_t i = 0; i < system.controls().count(); ++i)
        if (std::strcmp(system.controls()[i].name, "physicalDiameterCm") == 0) diameter = &system.controls()[i];
    REQUIRE(diameter != nullptr);
    CHECK(diameter->type == mm::ControlType::Uint8); CHECK(diameter->min == 0); CHECK(diameter->max == 255);
    CHECK_FALSE(diameter->readonly); CHECK_FALSE(diameter->live);
    CHECK(*static_cast<const uint8_t*>(diameter->ptr) == 0);
    mm::Scheduler scheduler;
    auto* owned = new mm::SystemModule(); owned->setName("System"); owned->setTypeName("SystemModule"); owned->defineControls();
    scheduler.addModule(owned);
    int32_t value = -1;
    REQUIRE(scheduler.getControlWide("System", "physicalDiameterCm", value)); CHECK(value == 0);
    REQUIRE(mm::applyStateDocument(scheduler, R"({"System":{"physicalDiameterCm":50}})").ok);
    REQUIRE(scheduler.getControlWide("System", "physicalDiameterCm", value)); CHECK(value == 50);
    char saved[8192]; mm::JsonSink sink(saved, sizeof(saved));
    mm::writeStateMember(sink, *owned);
    CHECK_FALSE(sink.overflowed()); CHECK(std::strstr(saved, "\"physicalDiameterCm\":50") != nullptr);
    CHECK_FALSE(mm::applyStateDocument(scheduler, R"({"System":{"physicalDiameterCm":256}})").ok);
    CHECK_FALSE(mm::applyStateDocument(scheduler, R"({"System":{"physicalDiameterCm":-1}})").ok);
    REQUIRE(scheduler.getControlWide("System", "physicalDiameterCm", value)); CHECK(value == 50);
    REQUIRE(mm::applyStateDocument(scheduler, R"({"System":{"physicalDiameterCm":0}})").ok);
    REQUIRE(scheduler.getControlWide("System", "physicalDiameterCm", value)); CHECK(value == 0);
    scheduler.release();
}

// Each boot feeds the next one what it left, as the ESP32 NVS does, so a sequence of power losses reads as the user sees it.
TEST_CASE("failed boots count crashes and supplies that gave out, and one replug ends a safe mode") {
    using mm::platform::BootEnd;
    struct Device {
        mm::platform::BootCount count;
        uint8_t boot(BootEnd end, bool young, uint16_t drawMa, bool gesture = false, uint16_t endDrawMa = 0) {
            count = mm::platform::countBoot(end, {gesture ? count.quickPowerOns : uint8_t(0), count.abnormalRestarts, young, drawMa, endDrawMa});
            return count.abnormalRestarts;
        }
        bool safe() const { return count.abnormalRestarts >= mm::MoonModule::kSafeModeRestarts; }
    };
    SUBCASE("replugging a working device never starts safe mode") {
        Device d;
        for (int i = 0; i < 5; ++i) CHECK(d.boot(BootEnd::PowerOn, false, 900) == 0);   // lit past the supply window
        for (int i = 0; i < 5; ++i) CHECK(d.boot(BootEnd::PowerOn, true, 0) == 0);      // dark
    }
    SUBCASE("unplugging a lit device early counts, a dark or settled one does not") {
        Device d;
        CHECK(d.boot(BootEnd::PowerOn, true, 900) == 1);    // lit and young: the supply may have given out
        CHECK(d.boot(BootEnd::PowerOn, true, 0) == 0);      // dark: someone unplugged it
        CHECK(d.boot(BootEnd::PowerOn, true, 900) == 1);
        CHECK(d.boot(BootEnd::PowerOn, false, 900) == 0);   // it had counted as good
    }
    SUBCASE("a supply that gives out twice starts safe mode, and one replug of the dark device ends it") {
        Device d;
        d.boot(BootEnd::PowerOn, true, 1200);
        d.boot(BootEnd::PowerOn, true, 1200);
        CHECK(d.safe());
        CHECK(d.count.failedDrawMa == 1200);   // a boot that follows runs under a limit below it, not dark
        d.boot(BootEnd::PowerOn, true, 0);   // safe mode keeps the LEDs dark, so its power loss is a replug
        CHECK_FALSE(d.safe());
        CHECK(d.count.failedDrawMa == 0);
    }
    SUBCASE("the switch-on gesture never counts as failed boots") {
        Device d;
        for (int i = 0; i < 4; ++i) d.boot(BootEnd::PowerOn, true, 900, i > 0);
        CHECK(d.count.abnormalRestarts == 0);
        CHECK_FALSE(d.safe());
        CHECK(d.count.quickPowerOns == 4);
    }
    SUBCASE("a brownout counts as a supply that gave out only under the lit LEDs, so a PD renegotiation does not") {
        Device d;
        CHECK(d.boot(BootEnd::Brownout, true, 0) == 0);
        CHECK(d.boot(BootEnd::Brownout, false, 900) == 0);
        CHECK(d.boot(BootEnd::Brownout, true, 900) == 1);
        CHECK(d.boot(BootEnd::Brownout, true, 900, true) == 2);   // a brownout inside the gesture window is no switch-on
        CHECK(d.safe());
    }
    SUBCASE("a brownout under the LEDs on show fails the boot at any age, from the draw on show") {
        Device d;
        CHECK(d.boot(BootEnd::Brownout, false, 900, false, 2400) == 1);   // an hour in, at full white
        CHECK(d.count.sagged);
        CHECK(d.count.failedDrawMa == 2400);   // the draw on show, not the young boot's
        CHECK(d.boot(BootEnd::Brownout, false, 0, false, 0) == 0);   // near dark: not the LEDs
        CHECK_FALSE(d.count.sagged);
        CHECK(d.boot(BootEnd::PowerOn, false, 0, false, 2400) == 0);   // a power-on is no brownout, whatever was noted
        CHECK_FALSE(d.count.sagged);
    }
    SUBCASE("crashes count whatever the LEDs drew, and a requested restart clears them") {
        Device d;
        d.boot(BootEnd::Abnormal, true, 0);
        d.boot(BootEnd::Abnormal, false, 0);
        CHECK(d.safe());
        d.boot(BootEnd::Requested, true, 0);
        CHECK(d.count.abnormalRestarts == 0);
        CHECK(d.count.quickPowerOns == 0);
    }
}
