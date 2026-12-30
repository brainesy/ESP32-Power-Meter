#pragma once
// Copy this file to secrets.hpp (which git ignores) and fill it in.
//
// The SmartShunt's "Instant readout" encryption key: 32 hexadecimal digits.
// In the VictronConnect app, open the shunt, then the cog, then the three
// dots, "Product info", and under "Instant readout via Bluetooth" (which must
// be switched on) press "Show" beside "Encryption data".
#define VICTRON_SHUNT_KEY ""

// A Victron Smart BatteryProtect, switched from the SmartShunt gauge. Its
// Bluetooth address, as "aa:bb:cc:dd:ee:ff", and its six-digit PIN (the one
// VictronConnect asks for when pairing). Leave either empty for no switch.
#define VICTRON_BP_ADDR ""
#define VICTRON_BP_PIN ""
