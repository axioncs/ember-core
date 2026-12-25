#pragma once

#include <string>

// config.yaml carries app tokens and CD keys. Every helper here enforces
// owner-only permissions and REPORTS failure instead of pretending success:
// a write path that could not apply the intended restrictive permissions
// must never be reported as having applied them. Kept free of ember
// dependencies so the contract is unit-testable on its own.
namespace EmberConfigPerms {

// Tighten an existing directory to owner-all (rwx for the owner only).
// Returns false when the mode could not be enforced.
bool makeDirOwnerOnly(const std::string& path);

// Tighten an existing file to owner-read|owner-write. Same contract.
bool makeFileOwnerOnly(const std::string& path);

// True when the file at path carries any permission beyond owner-only
// (group, other, or special bits). Detection only; heals nothing itself.
bool hasGroupOrOtherBits(const std::string& path);

// Publishes text atomically, enforcing that the published file is
// owner-only BEFORE the rename lands. When the temporary file cannot be
// tightened it is removed and nothing is published: a valid existing config
// survives a failed enforcement rather than being replaced by a leaky one.
bool writeFileTextAtomicOwnerOnly(const std::string& path, const std::string& text);

}