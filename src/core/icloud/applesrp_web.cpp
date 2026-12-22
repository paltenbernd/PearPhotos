// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
// The web version has no iCloud (and no OpenSSL): signing in to Apple always fails here.
// The rest of the iCloud code stays compiled, but the user interface never offers iCloud.
#include "applesrp.h"

// Creates a client without a secret.
AppleSrp::AppleSrp(const QByteArray &secretA)
    : m_a(secretA)
{
}

// No public value: iCloud is not available.
QByteArray AppleSrp::publicA() const
{
    return QByteArray();
}

// No password key: iCloud is not available.
QByteArray AppleSrp::passwordKey(const QString &, const QByteArray &, int, const QString &)
{
    return QByteArray();
}

// Every challenge fails: iCloud is not available.
bool AppleSrp::processChallenge(const QString &, const QByteArray &, const QByteArray &, const QByteArray &)
{
    return false;
}

// No proof.
QByteArray AppleSrp::m1() const
{
    return m_m1;
}

// No proof.
QByteArray AppleSrp::m2() const
{
    return m_m2;
}
