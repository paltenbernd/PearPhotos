// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
// The system keyring on macOS: generic passwords in the login Keychain
// (service "de.hda.pearphotos", account = the account id).
#include "keyring.h"
#include <CoreFoundation/CoreFoundation.h>
#include <QByteArray>
#include <Security/Security.h>
#include <memory>

namespace {

// The Keychain service name of Pear Photos: never change it, or saved passwords are lost.
const char kService[] = "de.hda.pearphotos";

// Releases a Core Foundation object.
struct CfRelease
{
    // Calls CFRelease() (nothing for null).
    void operator()(const void *object) const
    {
        if (object)
            CFRelease(object);
    }
};
using CfString = std::unique_ptr<const __CFString, CfRelease>;
using CfData = std::unique_ptr<const __CFData, CfRelease>;
using CfDictionary = std::unique_ptr<const __CFDictionary, CfRelease>;
using CfObject = std::unique_ptr<const void, CfRelease>;

// A Core Foundation string.
CfString cfString(const QString &text)
{
    return CfString(text.toCFString());
}

// A query dictionary from keys and values.
CfDictionary dictionary(const void **keys, const void **values, CFIndex count)
{
    return CfDictionary(CFDictionaryCreate(kCFAllocatorDefault, keys, values, count, &kCFTypeDictionaryKeyCallBacks,
                                           &kCFTypeDictionaryValueCallBacks));
}

} // namespace

// Whether the keyring can be used.
bool Keyring::available()
{
    return true;
}

// Stores (or overwrites) the password of an account.
bool Keyring::save(const QString &accountId, const QString &password)
{
    remove(accountId);
    const CfString service = cfString(QString::fromLatin1(kService));
    const CfString account = cfString(accountId);
    const CfString label = cfString(QStringLiteral("Pear Photos: %1").arg(accountId));
    const QByteArray bytes = password.toUtf8();
    const CfData data(CFDataCreate(kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(bytes.constData()),
                                   CFIndex(bytes.size())));
    const void *keys[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecAttrLabel, kSecValueData};
    const void *values[] = {kSecClassGenericPassword, service.get(), account.get(), label.get(), data.get()};
    const CfDictionary query = dictionary(keys, values, 5);
    return SecItemAdd(query.get(), nullptr) == errSecSuccess;
}

// The password of an account.
QString Keyring::load(const QString &accountId)
{
    const CfString service = cfString(QString::fromLatin1(kService));
    const CfString account = cfString(accountId);
    const void *keys[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData, kSecMatchLimit};
    const void *values[] = {kSecClassGenericPassword, service.get(), account.get(), kCFBooleanTrue,
                            kSecMatchLimitOne};
    const CfDictionary query = dictionary(keys, values, 5);
    CFTypeRef found = nullptr;
    if (SecItemCopyMatching(query.get(), &found) != errSecSuccess)
        return QString();
    const CfObject result(found); // released here
    if (!found || CFGetTypeID(found) != CFDataGetTypeID())
        return QString();
    return QString::fromUtf8(QByteArray::fromCFData(static_cast<CFDataRef>(found)));
}

// Removes the password of an account.
void Keyring::remove(const QString &accountId)
{
    const CfString service = cfString(QString::fromLatin1(kService));
    const CfString account = cfString(accountId);
    const void *keys[] = {kSecClass, kSecAttrService, kSecAttrAccount};
    const void *values[] = {kSecClassGenericPassword, service.get(), account.get()};
    const CfDictionary query = dictionary(keys, values, 3);
    SecItemDelete(query.get());
}
