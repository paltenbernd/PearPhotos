// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#pragma once

#include <QString>

// The keyring of the operating system, one item per account id:
// - Linux: the freedesktop.org Secret Service (keyring_linux.cpp),
// - macOS: the Keychain (keyring_mac.cpp),
// - elsewhere: none (keyring_none.cpp; the encrypted file is used alone).
namespace Keyring {

// Whether the keyring can be used.
bool available();

// Stores (or overwrites) the password of an account.
bool save(const QString &accountId, const QString &password);

// The password of an account; empty if there is none.
QString load(const QString &accountId);

// Removes the password of an account.
void remove(const QString &accountId);

} // namespace Keyring
