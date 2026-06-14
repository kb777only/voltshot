#pragma once

// Integrates voltshot into KDE Plasma as the default screenshot tool by binding
// the PrintScreen keys to it and stepping Spectacle aside.
//
//   Print        -> voltshot --full
//   Shift+Print  -> voltshot --region
//
// Both functions print a human-readable report and return a process exit code.
namespace Installer {
int install();
int uninstall();
} // namespace Installer
