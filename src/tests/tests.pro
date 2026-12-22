# Unit tests (Qt Test); each one runs right after it is built.
TEMPLATE = subdirs
SUBDIRS += tst_model tst_librarystore tst_credentialstore tst_exif tst_mediadecoder tst_videotools \
           tst_transferplan tst_webdav tst_icloudphotos tst_transferengine tst_libraryscanner \
           tst_singleinstance tst_appicon tst_translations tst_mainwindow

# CONFIG+=web_ui: the user interface of the web version on the desktop; only its own test
web_ui: SUBDIRS = tst_webui
