// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pear Photos in the browser: runs before the program starts (emcc --pre-js, see src/app/app.pro).
//
// 1. /pearphotos (index, settings, thumbnails) lives in the IndexedDB of the browser. It is
//    mounted and loaded before main() runs; Module.pearphotosPersist() saves it again (called by
//    the program every 30 seconds and after transfers, and here when the page is hidden).
// 2. The passwords are stored in the localStorage, encrypted with AES-GCM. The key is made by the
//    WebCrypto API as "not extractable" and kept in the IndexedDB "pearphotos-keys": it can be
//    used, but not read out. Before main() the passwords are decrypted into a file in the memory
//    of the tab (/tmp/pearphotos-secrets.json, never stored), which src/core/storage/keyring_web.cpp
//    reads; Module.pearphotosStoreSecrets() encrypts and stores them again after every change.

Module.preRun = [].concat(Module.preRun || []);
Module.preRun.push(function () {
    var persistentFolder = '/pearphotos';
    var secretsFile = '/tmp/pearphotos-secrets.json';
    var secretsItem = 'pearphotos.secrets';

    FS.mkdirTree(persistentFolder);
    FS.mkdirTree('/tmp');
    FS.mount(IDBFS, {}, persistentFolder);

    // --- the key (IndexedDB) ---
    function openKeyDatabase() {
        return new Promise(function (resolve, reject) {
            var request = indexedDB.open('pearphotos-keys', 1);
            request.onupgradeneeded = function () { request.result.createObjectStore('keys'); };
            request.onsuccess = function () { resolve(request.result); };
            request.onerror = function () { reject(request.error); };
        });
    }

    function readKey(database) {
        return new Promise(function (resolve, reject) {
            var request = database.transaction('keys', 'readonly').objectStore('keys').get('secrets');
            request.onsuccess = function () { resolve(request.result || null); };
            request.onerror = function () { reject(request.error); };
        });
    }

    function writeKey(database, key) {
        return new Promise(function (resolve, reject) {
            var transaction = database.transaction('keys', 'readwrite');
            transaction.objectStore('keys').put(key, 'secrets');
            transaction.oncomplete = function () { resolve(key); };
            transaction.onerror = function () { reject(transaction.error); };
        });
    }

    function theKey(create) {
        return openKeyDatabase().then(function (database) {
            return readKey(database).then(function (key) {
                if (key || !create)
                    return key;
                return crypto.subtle.generateKey({ name: 'AES-GCM', length: 256 }, false, ['encrypt', 'decrypt'])
                    .then(function (made) { return writeKey(database, made); });
            });
        });
    }

    function toBase64(bytes) {
        var text = '';
        for (var i = 0; i < bytes.length; ++i)
            text += String.fromCharCode(bytes[i]);
        return btoa(text);
    }

    function fromBase64(text) {
        var raw = atob(text);
        var bytes = new Uint8Array(raw.length);
        for (var i = 0; i < raw.length; ++i)
            bytes[i] = raw.charCodeAt(i);
        return bytes;
    }

    // decrypts the stored passwords into the memory of the tab
    function loadSecrets() {
        var stored = null;
        try {
            stored = JSON.parse(localStorage.getItem(secretsItem) || 'null');
        } catch (error) {
            stored = null;
        }
        if (!stored || !stored.iv || !stored.data)
            return Promise.resolve();
        return theKey(false).then(function (key) {
            if (!key)
                return; // the key is gone (site data partly deleted): the passwords cannot be read
            return crypto.subtle.decrypt({ name: 'AES-GCM', iv: fromBase64(stored.iv) }, key, fromBase64(stored.data))
                .then(function (plain) { FS.writeFile(secretsFile, new Uint8Array(plain)); });
        });
    }

    // encrypts and stores the passwords (in order, one change after the other)
    var storing = Promise.resolve();
    Module.pearphotosStoreSecrets = function (json) {
        storing = storing.then(function () {
            return theKey(true).then(function (key) {
                var iv = crypto.getRandomValues(new Uint8Array(12));
                return crypto.subtle.encrypt({ name: 'AES-GCM', iv: iv }, key, new TextEncoder().encode(json))
                    .then(function (cipher) {
                        localStorage.setItem(secretsItem, JSON.stringify({ iv: toBase64(iv), data: toBase64(new Uint8Array(cipher)) }));
                    });
            });
        }).catch(function (error) {
            console.warn('Pear Photos: the passwords could not be stored: ' + error);
        });
    };

    // --- saving /pearphotos into the IndexedDB ---
    var syncing = false;
    var syncAgain = false;
    Module.pearphotosPersist = function () {
        if (syncing) {
            syncAgain = true;
            return;
        }
        syncing = true;
        FS.syncfs(false, function (error) {
            syncing = false;
            if (error)
                console.warn('Pear Photos: the data could not be saved in the browser: ' + error);
            if (syncAgain) {
                syncAgain = false;
                Module.pearphotosPersist();
            }
        });
    };
    document.addEventListener('visibilitychange', function () {
        if (document.visibilityState === 'hidden')
            Module.pearphotosPersist();
    });
    window.addEventListener('pagehide', function () { Module.pearphotosPersist(); });

    // the program starts when both are loaded
    addRunDependency('pearphotos-start');
    var waiting = 2;
    function oneDone() {
        if (--waiting === 0)
            removeRunDependency('pearphotos-start');
    }
    // SQLite locks the index with a lock file (src/core/storage/librarystore.cpp). If the data was
    // saved while a thread was writing, the lock was saved with it and would block every start.
    // Before the program runs no lock can be valid (every tab has its own copy of the data).
    function removeStaleLocks(folder) {
        var names = [];
        try {
            names = FS.readdir(folder);
        } catch (error) {
            return;
        }
        names.forEach(function (name) {
            if (name.slice(-5) !== '.lock')
                return;
            var path = folder + '/' + name;
            try {
                if (FS.isDir(FS.stat(path).mode))
                    FS.rmdir(path);
                else
                    FS.unlink(path);
            } catch (error) {
                console.warn('Pear Photos: ' + path + ' could not be removed: ' + error);
            }
        });
    }

    FS.syncfs(true, function (error) {
        if (error)
            console.warn('Pear Photos: the saved data could not be loaded: ' + error);
        removeStaleLocks(persistentFolder);
        oneDone();
    });
    loadSecrets().catch(function (error) {
        console.warn('Pear Photos: the passwords could not be read: ' + error);
    }).then(oneDone);

    // ask the browser to keep the data (otherwise it may delete it when space runs short)
    if (navigator.storage && navigator.storage.persist)
        navigator.storage.persist();
});
