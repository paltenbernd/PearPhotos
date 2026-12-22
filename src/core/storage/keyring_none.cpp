// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
// No system keyring on this platform: the encrypted file of CredentialStore is used alone.
#include "keyring.h"

// Whether the keyring can be used.
bool Keyring::available()
{
    return false;
}

// Stores the password of an account.
bool Keyring::save(const QString &, const QString &)
{
    return false;
}

// The password of an account.
QString Keyring::load(const QString &)
{
    return QString();
}

// Removes the password of an account.
void Keyring::remove(const QString &)
{
}
