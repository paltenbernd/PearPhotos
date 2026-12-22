#include "settingspage.h"
#include "web/webplatform.h"
#include "icloud/icloudsecret.h"
#include "network/webdavclient.h"
#include "settings/appsettings.h"
#include "theme.h"
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QUrl>

namespace {

// Orders folder names case-insensitively.
bool folderLess(const QString &a, const QString &b)
{
    return a.compare(b, Qt::CaseInsensitive) < 0;
}

} // namespace

// Creates an empty model.
AccountListModel::AccountListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

// Replaces the accounts.
void AccountListModel::setAccounts(const QList<Account> &accounts)
{
    beginResetModel();
    m_accounts = accounts;
    endResetModel();
}

// The account in a row.
Account AccountListModel::accountAt(int row) const
{
    return m_accounts.value(row);
}

// Number of rows.
int AccountListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_accounts.size());
}

// Text and symbol of a row.
QVariant AccountListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_accounts.size())
        return QVariant();
    const Account &account = m_accounts.at(index.row());
    if (role == Qt::DisplayRole) {
        QString kind;
        if (account.isICloud())
            kind = tr("iCloud Photos - %1").arg(account.loginName);
        else if (account.isLocal())
            kind = tr("Local Nextcloud folder (no account data) - %1").arg(account.localRoot());
        else
            kind = tr("Nextcloud online - %1 on %2").arg(account.loginName, QUrl(account.serverUrl).host());
        QString text = account.name + QStringLiteral("\n") + kind;
        if (account.isOnlineNextcloud()) { // which folders are shown (the local kinds are a folder themselves)
            QStringList paths;
            for (const PhotoFolder &folder : account.folders)
                paths.append(folder.remotePath);
            text += QStringLiteral("\n")
                + (paths.isEmpty() ? tr("No photo folder chosen yet: select the account and click \"Add Folder ...\"")
                                   : tr("Photo folders: %1").arg(paths.join(QStringLiteral(", "))));
        }
        return text;
    }
    if (role == Qt::DecorationRole)
        return Theme::icon(account.isLocal() ? Theme::Glyph::Folder : Theme::Glyph::Cloud, Theme::pearGreen());
    return QVariant();
}

// Creates an empty model.
FolderListModel::FolderListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

// Replaces the folders.
void FolderListModel::setFolders(const QList<PhotoFolder> &folders)
{
    beginResetModel();
    m_folders = folders;
    endResetModel();
}

// Number of rows.
int FolderListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_folders.size());
}

// Text and symbol of a row.
QVariant FolderListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_folders.size())
        return QVariant();
    if (role == Qt::DisplayRole)
        return m_folders.at(index.row()).remotePath;
    if (role == Qt::DecorationRole)
        return Theme::icon(Theme::Glyph::Folder, Theme::pearGreen());
    return QVariant();
}

// Works on the index and the credential store.
SettingsPage::SettingsPage(LibraryStore &store, CredentialStore &credentials, QWidget *parent)
    : QWidget(parent)
    , m_store(store)
    , m_credentials(credentials)
    , m_pollTimer(std::make_unique<QTimer>())
    , m_accountModel(std::make_unique<AccountListModel>())
    , m_folderModel(std::make_unique<FolderListModel>())
    , m_pickerModel(std::make_unique<QStringListModel>())
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_headerLayout(std::make_unique<QHBoxLayout>())
    , m_stack(std::make_unique<QStackedWidget>())
    , m_listPage(std::make_unique<QWidget>())
    , m_nextcloudPage(std::make_unique<QWidget>())
    , m_icloudPage(std::make_unique<QWidget>())
    , m_pickerPage(std::make_unique<QWidget>())
    , m_folderBox(std::make_unique<QWidget>())
    , m_listLayout(std::make_unique<QVBoxLayout>())
    , m_accountButtons(std::make_unique<QHBoxLayout>())
    , m_intervalLayout(std::make_unique<QHBoxLayout>())
    , m_folderLayout(std::make_unique<QVBoxLayout>())
    , m_folderButtons(std::make_unique<QHBoxLayout>())
    , m_nextcloudLayout(std::make_unique<QVBoxLayout>())
    , m_nextcloudForm(std::make_unique<QFormLayout>())
    , m_nextcloudButtons(std::make_unique<QHBoxLayout>())
    , m_icloudLayout(std::make_unique<QVBoxLayout>())
    , m_icloudForm(std::make_unique<QFormLayout>())
    , m_icloudButtons(std::make_unique<QHBoxLayout>())
    , m_pickerLayout(std::make_unique<QVBoxLayout>())
    , m_pickerButtons(std::make_unique<QHBoxLayout>())
    , m_backButton(std::make_unique<QToolButton>())
    , m_title(std::make_unique<QLabel>(tr("Accounts and Settings")))
    , m_listHint(std::make_unique<QLabel>())
    , m_accountList(std::make_unique<QListView>())
    , m_addNextcloudButton(std::make_unique<QPushButton>(tr("Add Nextcloud (Online) ...")))
    , m_addLocalButton(std::make_unique<QPushButton>(tr("Add Local Nextcloud Folder ...")))
    , m_addICloudButton(std::make_unique<QPushButton>(tr("Add iCloud Account ...")))
    , m_removeButton(std::make_unique<QPushButton>(tr("Remove Account")))
    , m_intervalLabel(std::make_unique<QLabel>(tr("Refresh every")))
    , m_interval(std::make_unique<QSpinBox>())
    , m_folderTitle(std::make_unique<QLabel>())
    , m_folderList(std::make_unique<QListView>())
    , m_addFolderButton(std::make_unique<QPushButton>(tr("Add Folder ...")))
    , m_removeFolderButton(std::make_unique<QPushButton>(tr("Remove Folder")))
    , m_nextcloudIntro(std::make_unique<QLabel>())
    , m_nextcloudName(std::make_unique<QLineEdit>())
    , m_nextcloudServer(std::make_unique<QLineEdit>())
    , m_browserButton(std::make_unique<QPushButton>(tr("Log In in the Browser ...")))
    , m_orLabel(std::make_unique<QLabel>())
    , m_nextcloudUser(std::make_unique<QLineEdit>())
    , m_nextcloudPassword(std::make_unique<QLineEdit>())
    , m_nextcloudNextStep(std::make_unique<QLabel>())
    , m_connectButton(std::make_unique<QPushButton>(tr("Connect")))
    , m_nextcloudCancel(std::make_unique<QPushButton>(tr("Cancel")))
    , m_nextcloudStatus(std::make_unique<QLabel>())
    , m_icloudIntro(std::make_unique<QLabel>())
    , m_icloudName(std::make_unique<QLineEdit>())
    , m_appleId(std::make_unique<QLineEdit>())
    , m_applePassword(std::make_unique<QLineEdit>())
    , m_signInButton(std::make_unique<QPushButton>(tr("Sign In")))
    , m_icloudCancel(std::make_unique<QPushButton>(tr("Cancel")))
    , m_codeRow(std::make_unique<QWidget>())
    , m_codeRowLayout(std::make_unique<QHBoxLayout>())
    , m_code(std::make_unique<QLineEdit>())
    , m_requestCodeButton(std::make_unique<QPushButton>(tr("Request Code")))
    , m_smsButton(std::make_unique<QPushButton>())
    , m_icloudStatus(std::make_unique<QLabel>())
    , m_pickerIntro(std::make_unique<QLabel>())
    , m_pickerPathLabel(std::make_unique<QLabel>())
    , m_pickerList(std::make_unique<QListView>())
    , m_pickerUpButton(std::make_unique<QPushButton>(tr("Up")))
    , m_pickerCancel(std::make_unique<QPushButton>(tr("Cancel")))
    , m_pickerChooseButton(std::make_unique<QPushButton>(tr("Use This Folder")))
    , m_pickerStatus(std::make_unique<QLabel>())
{
    // header
    m_backButton->setIcon(Theme::icon(Theme::Glyph::Back, Theme::pearGreen()));
    m_backButton->setText(tr("Photos"));
    m_backButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_backButton->setAutoRaise(true);
    m_headerLayout->addWidget(m_backButton.get());
    m_headerLayout->addWidget(m_title.get(), 1);

    // account list
    m_listHint->setWordWrap(true);
    m_listHint->setTextFormat(Qt::PlainText); // "<year>/<month>" is no HTML tag
    if (WebPlatform::isWeb())
        m_listHint->setText(
            tr("Pear Photos shows the photos and videos of your Nextcloud. Sign in in the browser or with an app "
               "password, then choose one or more folders (sub-folders are included).\n"
               "Nextcloud favorites are the files in the folder \"Favorites\" directly inside a photo "
               "folder, so a gallery app on the phone (e.g. Fossify Gallery) shows the same favorites. "
               "Marking a favorite moves the file there; removing the mark moves it back."));
    else
        m_listHint->setText(tr("Pear Photos shows the photos and videos of all sources. There are three kinds:\n"
                               "- Nextcloud (online): reached over the network; needs the account data. Choose one or "
                               "more folders (sub-folders are included).\n"
                               "- Local Nextcloud folder: a folder on this computer that the Nextcloud desktop client "
                               "keeps in sync. It is just a folder, so no account data is needed.\n"
                               "- iCloud: needs Apple ID, password and a two-factor code.\n"
                               "From iCloud, photos and videos can be moved into a Nextcloud folder; they become JPEG and "
                               "MP4 files and keep their date; they go into \"Apple/<year>/<month>\" of the folder.\n"
                               "Nextcloud favorites are the files in the folder \"Favorites\" directly inside a photo "
                               "folder, so a gallery app on the phone (e.g. Fossify Gallery) shows the same favorites. "
                               "Marking a favorite moves the file there; removing the mark moves it back."));
    m_accountList->setModel(m_accountModel.get());
    m_accountList->setIconSize(QSize(28, 28));
    m_accountList->setSpacing(4);
    m_accountList->setMaximumHeight(220); // three lines per account (online: its photo folders)
    m_accountButtons->addWidget(m_addNextcloudButton.get());
    m_accountButtons->addWidget(m_addLocalButton.get());
    m_accountButtons->addWidget(m_addICloudButton.get());
    m_accountButtons->addStretch(1);
    m_accountButtons->addWidget(m_removeButton.get());

    m_folderList->setModel(m_folderModel.get());
    m_folderList->setIconSize(QSize(24, 24));
    m_folderList->setSpacing(3);
    m_folderButtons->addWidget(m_addFolderButton.get());
    m_folderButtons->addWidget(m_removeFolderButton.get());
    m_folderButtons->addStretch(1);
    m_folderTitle->setWordWrap(true);
    m_folderLayout->setContentsMargins(0, 8, 0, 0);
    m_folderLayout->addWidget(m_folderTitle.get());
    m_folderLayout->addWidget(m_folderList.get(), 1);
    m_folderLayout->addLayout(m_folderButtons.get());
    m_folderBox->setLayout(m_folderLayout.get());

    m_interval->setRange(1, 240);
    m_interval->setSuffix(tr(" min"));
    m_interval->setValue(AppSettings::syncIntervalMinutes());
    m_intervalLayout->addWidget(m_intervalLabel.get());
    m_intervalLayout->addWidget(m_interval.get());
    m_intervalLayout->addStretch(1);
    m_listLayout->addWidget(m_listHint.get());
    m_listLayout->addWidget(m_accountList.get());
    m_listLayout->addLayout(m_accountButtons.get());
    m_listLayout->addWidget(m_folderBox.get(), 1);
    m_listLayout->addSpacing(8);
    m_listLayout->addLayout(m_intervalLayout.get());
    m_listLayout->addStretch(0); // takes the space while no Nextcloud account is selected
    m_listPage->setLayout(m_listLayout.get());

    // Nextcloud form
    m_nextcloudIntro->setWordWrap(true);
    m_nextcloudIntro->setText(tr("Enter the address of your Nextcloud. The easiest way is to log in in the browser "
                                 "(two-factor authentication works there too); Nextcloud then gives Pear Photos an "
                                 "app password of its own. Afterwards you choose the folders with your photos. "
                                 "Pear Photos then works over the network only; a folder synced by the desktop "
                                 "client is added as \"Local Nextcloud Folder\" instead."));
    m_nextcloudName->setPlaceholderText(tr("e.g. Nextcloud private"));
    m_nextcloudServer->setPlaceholderText(QStringLiteral("https://cloud.example.org"));
    m_nextcloudPassword->setEchoMode(QLineEdit::Password);
    m_nextcloudNextStep->setText(tr("Next step: after connecting you choose the folder with your photos and "
                                    "videos on the server (its sub-folders are included). More folders can be "
                                    "added later with \"Add Folder ...\"."));
    m_nextcloudNextStep->setWordWrap(true);
    QFont hintFont = m_nextcloudNextStep->font();
    hintFont.setBold(true);
    m_nextcloudNextStep->setFont(hintFont);
    m_orLabel->setText(tr("Or with user name and app password (Nextcloud: Settings > Security):"));
    m_orLabel->setWordWrap(true);
    m_nextcloudStatus->setWordWrap(true);
    m_nextcloudForm->addRow(tr("Name:"), m_nextcloudName.get());
    m_nextcloudForm->addRow(tr("Server:"), m_nextcloudServer.get());
    m_nextcloudForm->addRow(QString(), m_browserButton.get());
    m_nextcloudForm->addRow(m_orLabel.get());
    m_nextcloudForm->addRow(tr("User name:"), m_nextcloudUser.get());
    m_nextcloudForm->addRow(tr("App password:"), m_nextcloudPassword.get());
    m_nextcloudButtons->addStretch(1);
    m_nextcloudButtons->addWidget(m_nextcloudCancel.get());
    m_nextcloudButtons->addWidget(m_connectButton.get());
    m_nextcloudLayout->addWidget(m_nextcloudIntro.get());
    m_nextcloudLayout->addLayout(m_nextcloudForm.get());
    m_nextcloudLayout->addWidget(m_nextcloudNextStep.get());
    m_nextcloudLayout->addWidget(m_nextcloudStatus.get());
    m_nextcloudLayout->addLayout(m_nextcloudButtons.get());
    m_nextcloudLayout->addStretch(1);
    m_nextcloudPage->setLayout(m_nextcloudLayout.get());

    // iCloud form
    m_icloudIntro->setWordWrap(true);
    m_icloudIntro->setText(tr("Pear Photos reads your iCloud photos the way the iCloud web site does. Apple offers no "
                              "official interface for this, so it may stop working when Apple changes something. "
                              "Pear Photos only marks favorites and moves photos to \"Recently Deleted\" after they "
                              "were copied to Nextcloud. With Advanced Data Protection you have to allow \"Access "
                              "iCloud Data on the Web\" on your iPhone."));
    m_icloudName->setText(QStringLiteral("iCloud"));
    m_appleId->setPlaceholderText(QStringLiteral("name@icloud.com"));
    m_applePassword->setEchoMode(QLineEdit::Password);
    m_code->setPlaceholderText(QStringLiteral("123456"));
    m_code->setMaxLength(8);
    m_codeRowLayout->setContentsMargins(0, 0, 0, 0);
    m_code->setToolTip(tr("The six-digit code Apple shows on your iPhone, iPad or Mac."));
    m_requestCodeButton->setToolTip(tr("Apple ID and password are checked, then Apple shows a code on your Apple devices."));
    m_codeRowLayout->addWidget(m_code.get(), 1);
    m_codeRowLayout->addWidget(m_requestCodeButton.get());
    m_codeRow->setLayout(m_codeRowLayout.get());
    m_smsButton->setVisible(false);
    m_icloudStatus->setWordWrap(true);
    m_icloudForm->addRow(tr("Name:"), m_icloudName.get());
    m_icloudForm->addRow(tr("Apple ID:"), m_appleId.get());
    m_icloudForm->addRow(tr("Password:"), m_applePassword.get());
    m_icloudForm->addRow(tr("Code:"), m_codeRow.get());
    m_icloudForm->addRow(QString(), m_smsButton.get());
    m_icloudButtons->addStretch(1);
    m_icloudButtons->addWidget(m_icloudCancel.get());
    m_icloudButtons->addWidget(m_signInButton.get());
    m_icloudLayout->addWidget(m_icloudIntro.get());
    m_icloudLayout->addLayout(m_icloudForm.get());
    m_icloudLayout->addWidget(m_icloudStatus.get());
    m_icloudLayout->addLayout(m_icloudButtons.get());
    m_icloudLayout->addStretch(1);
    m_icloudPage->setLayout(m_icloudLayout.get());

    // folder picker
    m_pickerIntro->setWordWrap(true);
    m_pickerList->setModel(m_pickerModel.get());
    m_pickerList->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pickerStatus->setWordWrap(true);
    m_pickerButtons->addWidget(m_pickerUpButton.get());
    m_pickerButtons->addStretch(1);
    m_pickerButtons->addWidget(m_pickerCancel.get());
    m_pickerButtons->addWidget(m_pickerChooseButton.get());
    m_pickerLayout->addWidget(m_pickerIntro.get());
    m_pickerLayout->addWidget(m_pickerPathLabel.get());
    m_pickerLayout->addWidget(m_pickerList.get(), 1);
    m_pickerLayout->addWidget(m_pickerStatus.get());
    m_pickerLayout->addLayout(m_pickerButtons.get());
    m_pickerPage->setLayout(m_pickerLayout.get());

    m_stack->addWidget(m_listPage.get());
    m_stack->addWidget(m_nextcloudPage.get());
    m_stack->addWidget(m_icloudPage.get());
    m_stack->addWidget(m_pickerPage.get());
    m_layout->setContentsMargins(24, 12, 24, 16);
    m_layout->addLayout(m_headerLayout.get());
    m_layout->addWidget(m_stack.get(), 1);
    setLayout(m_layout.get());
    updateFonts();

    if (WebPlatform::isWeb()) {
        // web version: only Nextcloud, always the one behind the proxy of the web server
        m_addLocalButton->hide();
        m_addICloudButton->hide();
        m_nextcloudForm->setRowVisible(m_nextcloudServer.get(), false);
    }

    m_pollTimer->setInterval(2000);
    connect(m_pollTimer.get(), &QTimer::timeout, this, &SettingsPage::onPollLogin);
    connect(m_backButton.get(), &QToolButton::clicked, this, &SettingsPage::backRequested);
    connect(m_addNextcloudButton.get(), &QPushButton::clicked, this, &SettingsPage::onAddNextcloud);
    connect(m_addLocalButton.get(), &QPushButton::clicked, this, &SettingsPage::onAddLocalFolder);
    connect(m_addICloudButton.get(), &QPushButton::clicked, this, &SettingsPage::onAddICloud);
    connect(m_removeButton.get(), &QPushButton::clicked, this, &SettingsPage::onRemove);
    connect(m_accountList->selectionModel(), &QItemSelectionModel::currentChanged, this, &SettingsPage::onAccountSelected);
    connect(m_addFolderButton.get(), &QPushButton::clicked, this, &SettingsPage::onAddFolder);
    connect(m_removeFolderButton.get(), &QPushButton::clicked, this, &SettingsPage::onRemoveFolder);
    connect(m_browserButton.get(), &QPushButton::clicked, this, &SettingsPage::onBrowserLogin);
    connect(m_connectButton.get(), &QPushButton::clicked, this, &SettingsPage::onConnectNextcloud);
    connect(m_nextcloudCancel.get(), &QPushButton::clicked, this, &SettingsPage::onCancelForm);
    connect(m_signInButton.get(), &QPushButton::clicked, this, &SettingsPage::onICloudSignIn);
    connect(m_smsButton.get(), &QPushButton::clicked, this, &SettingsPage::onICloudSendSms);
    connect(m_requestCodeButton.get(), &QPushButton::clicked, this, &SettingsPage::onICloudRequestCode);
    connect(m_code.get(), &QLineEdit::returnPressed, this, &SettingsPage::onICloudSignIn);
    connect(m_icloudCancel.get(), &QPushButton::clicked, this, &SettingsPage::onCancelForm);
    connect(m_pickerList.get(), &QListView::activated, this, &SettingsPage::onPickerEnter);
    connect(m_pickerList.get(), &QListView::doubleClicked, this, &SettingsPage::onPickerEnter);
    connect(m_pickerUpButton.get(), &QPushButton::clicked, this, &SettingsPage::onPickerUp);
    connect(m_pickerChooseButton.get(), &QPushButton::clicked, this, &SettingsPage::onPickerChoose);
    connect(m_pickerCancel.get(), &QPushButton::clicked, this, &SettingsPage::onCancelForm);
    connect(m_interval.get(), &QSpinBox::valueChanged, this, &SettingsPage::onIntervalChanged);
    reload();
}

// Destroys the parts (members go in reverse order of declaration).
SettingsPage::~SettingsPage()
{
    m_pollTimer->stop();
}

// Shows the current accounts.
void SettingsPage::reload()
{
    const QString selected = selectedAccount().id;
    m_accountModel->setAccounts(m_store.accounts());
    int current = m_accountModel->rowCount() > 0 ? 0 : -1;
    for (int row = 0; row < m_accountModel->rowCount(); ++row) {
        if (m_accountModel->accountAt(row).id == selected)
            current = row;
    }
    if (current >= 0)
        m_accountList->setCurrentIndex(m_accountModel->index(current));
    onAccountSelected();
}

// Adapts sizes after the display size changed.
void SettingsPage::updateFonts()
{
    QFont titleFont = QApplication::font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.35);
    m_title->setFont(titleFont);
}

// The selected account.
Account SettingsPage::selectedAccount() const
{
    const QModelIndex index = m_accountList->currentIndex();
    return index.isValid() ? m_accountModel->accountAt(index.row()) : Account();
}

// Shows a message under a form.
void SettingsPage::setStatus(QLabel &label, const QString &text, bool error)
{
    label.setText(text);
    QPalette pal = label.palette();
    pal.setColor(QPalette::WindowText, error ? QColor(0xD7, 0x3A, 0x2F) : Theme::secondaryText());
    label.setPalette(pal);
}

// Enables or disables the forms while a request runs.
void SettingsPage::setBusy(bool busy)
{
    m_nextcloudPage->setEnabled(!busy);
    m_icloudPage->setEnabled(!busy);
    m_pickerPage->setEnabled(!busy);
    if (busy)
        QApplication::setOverrideCursor(Qt::BusyCursor);
    else
        QApplication::restoreOverrideCursor();
}

// Enables the buttons that need a selected account and shows its folders.
void SettingsPage::onAccountSelected()
{
    const Account account = selectedAccount();
    m_removeButton->setEnabled(!account.id.isEmpty());
    showFolders();
}

// Shows the folders of the selected online Nextcloud account.
void SettingsPage::showFolders()
{
    const Account account = selectedAccount();
    const bool online = !account.id.isEmpty() && account.isOnlineNextcloud();
    m_folderBox->setVisible(online);
    if (!online) {
        m_folderModel->setFolders(QList<PhotoFolder>());
        return;
    }
    m_folderTitle->setText(tr("Folders of \"%1\" on the server (with all sub-folders):").arg(account.name));
    m_folderModel->setFolders(account.folders);
    m_removeFolderButton->setEnabled(!account.folders.isEmpty());
    if (!m_folderList->currentIndex().isValid() && !account.folders.isEmpty())
        m_folderList->setCurrentIndex(m_folderModel->index(0));
}

// Opens the Nextcloud form.
void SettingsPage::onAddNextcloud()
{
    m_nextcloudName->clear();
    m_nextcloudServer->clear();
    if (WebPlatform::isWeb())
        m_nextcloudServer->setText(WebPlatform::nextcloudUrl());
    m_nextcloudUser->clear();
    m_nextcloudPassword->clear();
    setStatus(*m_nextcloudStatus, QString(), false);
    m_stack->setCurrentWidget(m_nextcloudPage.get());
    if (WebPlatform::isWeb())
        m_nextcloudName->setFocus();
    else
        m_nextcloudServer->setFocus();
}

// Adds a local folder that the Nextcloud desktop client keeps in sync (no account data).
void SettingsPage::onAddLocalFolder()
{
    const QString chosen = QFileDialog::getExistingDirectory(this, tr("Local Nextcloud Folder"), QDir::homePath());
    if (chosen.isEmpty())
        return;
    const QString directory = Account::normalizePath(QDir::cleanPath(chosen));
    const QList<Account> accounts = m_store.accounts();
    for (const Account &existing : accounts) {
        if (existing.isLocal() && (Account::isInside(directory, existing.localRoot())
                                   || Account::isInside(existing.localRoot(), directory))) {
            QMessageBox::information(this, tr("Local Nextcloud Folder"),
                                     tr("This folder overlaps with \"%1\", which is shown already.").arg(existing.name));
            return;
        }
    }
    Account account;
    account.id = Account::generateId();
    account.type = Account::Type::LocalFolder;
    account.name = QFileInfo(directory).fileName().isEmpty() ? directory : QFileInfo(directory).fileName();
    account.position = int(accounts.size());
    account.folders = {PhotoFolder{directory}};
    if (!m_store.saveAccount(account)) {
        QMessageBox::warning(this, tr("Local Nextcloud Folder"), tr("The account could not be saved."));
        return;
    }
    reload();
    for (int row = 0; row < m_accountModel->rowCount(); ++row) {
        if (m_accountModel->accountAt(row).id == account.id)
            m_accountList->setCurrentIndex(m_accountModel->index(row));
    }
    emit accountsChanged();
}

// Opens the iCloud form.
void SettingsPage::onAddICloud()
{
    m_appleId->clear();
    m_applePassword->clear();
    m_code->clear();
    m_codePending = false;
    m_icloudAuth.reset();
    m_icloudHttp.reset();
    m_smsButton->setVisible(false);
    m_requestCodeButton->setText(tr("Request Code"));
    setStatus(*m_icloudStatus, QString(), false);
    m_stack->setCurrentWidget(m_icloudPage.get());
    m_appleId->setFocus();
}

// Back to the list without adding.
void SettingsPage::onCancelForm()
{
    m_pollTimer->stop();
    m_flow.reset();
    m_flowHttp.reset();
    m_icloudAuth.reset();
    m_icloudHttp.reset();
    m_stack->setCurrentWidget(m_listPage.get());
    reload();
}

// Removes the selected account (its photos stay on the server).
void SettingsPage::onRemove()
{
    const Account account = selectedAccount();
    if (account.id.isEmpty())
        return;
    m_removeId = account.id;
    m_question = std::make_unique<QMessageBox>(
        QMessageBox::Question, tr("Remove Account"),
        account.isLocal()
            ? tr("Remove the local folder \"%1\" from Pear Photos? The folder and its files stay untouched.")
                  .arg(account.name)
            : tr("Remove the account \"%1\" from Pear Photos? The photos stay on the server; only the index and "
                 "the stored password are removed.").arg(account.name),
        QMessageBox::Yes | QMessageBox::No, this);
    connect(m_question.get(), &QMessageBox::finished, this, &SettingsPage::onRemoveAnswered);
    m_question->open(); // never exec(): the browser cannot wait
}

// The answer to "Remove Account".
void SettingsPage::onRemoveAnswered()
{
    const QString id = m_removeId;
    m_removeId.clear();
    if (id.isEmpty() || !m_question || m_question->standardButton(m_question->clickedButton()) != QMessageBox::Yes)
        return;
    const Account account = m_store.account(id);
    if (account.id.isEmpty())
        return;
    m_store.removeAccount(account.id);
    m_credentials.deletePassword(account.id);
    reload();
    emit accountsChanged();
}

// Adds a folder to the selected Nextcloud account.
void SettingsPage::onAddFolder()
{
    const Account account = selectedAccount();
    if (!account.id.isEmpty() && account.isOnlineNextcloud())
        openPicker(account);
}

// Removes the selected folder.
void SettingsPage::onRemoveFolder()
{
    Account account = selectedAccount();
    const QModelIndex index = m_folderList->currentIndex();
    if (account.id.isEmpty() || !index.isValid() || index.row() >= account.folders.size())
        return;
    account.folders.removeAt(index.row());
    m_store.saveAccount(account);
    reload();
    emit accountsChanged();
}

// Starts the login in the browser (Nextcloud Login Flow v2).
void SettingsPage::onBrowserLogin()
{
    const QString server = m_nextcloudServer->text().trimmed();
    if (server.isEmpty()) {
        setStatus(*m_nextcloudStatus, tr("Please enter the address of your Nextcloud."), true);
        return;
    }
    m_flowHttp = std::make_unique<HttpSession>();
    m_flow = std::make_unique<LoginFlow>(*m_flowHttp);
    QUrl loginUrl;
    QString error;
    setBusy(true);
    const bool started = m_flow->start(server, loginUrl, error);
    setBusy(false);
    if (!started) {
        setStatus(*m_nextcloudStatus, error, true);
        return;
    }
    m_flowServer = server;
    m_pollCount = 0;
    QDesktopServices::openUrl(loginUrl);
    setStatus(*m_nextcloudStatus, tr("Please log in in the browser and allow access. Pear Photos waits ..."), false);
    m_pollTimer->start();
}

// Asks Nextcloud whether the browser login is done.
void SettingsPage::onPollLogin()
{
    if (!m_flow) {
        m_pollTimer->stop();
        return;
    }
    if (++m_pollCount > 600) { // 20 minutes
        m_pollTimer->stop();
        setStatus(*m_nextcloudStatus, tr("The login in the browser was not finished in time."), true);
        return;
    }
    m_pollTimer->stop();
    QString server;
    QString user;
    QString password;
    const LoginFlow::PollResult result = m_flow->poll(server, user, password);
    if (result == LoginFlow::PollResult::Pending) {
        m_pollTimer->start();
        return;
    }
    if (result == LoginFlow::PollResult::Failed) {
        setStatus(*m_nextcloudStatus, tr("Nextcloud refused the login."), true);
        return;
    }
    finishNextcloud(server.isEmpty() ? m_flowServer : server, user, password);
}

// Connects with user name and app password.
void SettingsPage::onConnectNextcloud()
{
    const QString server = m_nextcloudServer->text().trimmed();
    if (server.isEmpty() || m_nextcloudUser->text().trimmed().isEmpty() || m_nextcloudPassword->text().isEmpty()) {
        setStatus(*m_nextcloudStatus, tr("Please enter server, user name and app password."), true);
        return;
    }
    finishNextcloud(server, m_nextcloudUser->text().trimmed(), m_nextcloudPassword->text());
}

// Checks the Nextcloud credentials and adds the account.
void SettingsPage::finishNextcloud(const QString &reportedServer, const QString &user, const QString &password)
{
    // web version: the address the Nextcloud names is not reachable from the page, the proxy is
    const QString server = WebPlatform::isWeb() ? WebPlatform::nextcloudUrl() : reportedServer;
    setBusy(true);
    HttpSession http;
    WebDavClient dav(http, server, QString(), user, password);
    QString userId;
    const bool ok = dav.fetchUserId(userId);
    setBusy(false);
    if (!ok) {
        setStatus(*m_nextcloudStatus, dav.errorString(), true);
        return;
    }
    Account account;
    account.id = Account::generateId();
    account.type = Account::Type::Nextcloud;
    account.serverUrl = server.contains(QLatin1String("://")) ? server : QStringLiteral("https://") + server;
    while (account.serverUrl.endsWith(QLatin1Char('/')))
        account.serverUrl.chop(1);
    account.loginName = user;
    account.userId = userId;
    account.name = m_nextcloudName->text().trimmed();
    if (account.name.isEmpty())
        account.name = QStringLiteral("Nextcloud (%1)").arg(QUrl(account.serverUrl).host());
    account.position = int(m_store.accounts().size());
    if (!m_credentials.savePassword(account.id, password) || !m_store.saveAccount(account)) {
        setStatus(*m_nextcloudStatus, tr("The account could not be saved."), true);
        return;
    }
    m_flow.reset();
    m_flowHttp.reset();
    m_nextcloudPassword->clear();
    reload();
    for (int row = 0; row < m_accountModel->rowCount(); ++row) {
        if (m_accountModel->accountAt(row).id == account.id)
            m_accountList->setCurrentIndex(m_accountModel->index(row));
    }
    emit accountsChanged();
    openPicker(account); // the next step: the photo folder
}

// "Sign In": checks the code if Apple waits for one, otherwise starts the sign-in.
void SettingsPage::onICloudSignIn()
{
    if (!m_codePending) {
        startICloudSignIn();
        return;
    }
    if (m_code->text().trimmed().isEmpty()) {
        setStatus(*m_icloudStatus, tr("Please enter the code shown on your Apple device."), true);
        m_code->setFocus();
        return;
    }
    confirmICloudCode();
}

// "Request Code": starts the sign-in (Apple then sends a code) or asks Apple for a new code.
void SettingsPage::onICloudRequestCode()
{
    if (!m_codePending) {
        startICloudSignIn();
        return;
    }
    setBusy(true);
    const bool sent = m_icloudAuth->requestDeviceCode();
    setBusy(false);
    if (sent) {
        m_code->clear();
        m_code->setFocus();
    }
    setStatus(*m_icloudStatus, sent ? tr("Apple sent a new code to your Apple devices.") : m_icloudAuth->errorString(),
              !sent);
}

// First sign-in step: Apple ID and password; Apple then sends the code.
void SettingsPage::startICloudSignIn()
{
    if (m_appleId->text().trimmed().isEmpty() || m_applePassword->text().isEmpty()) {
        setStatus(*m_icloudStatus, tr("Please enter Apple ID and password."), true);
        return;
    }
    m_codePending = false;
    m_smsButton->setVisible(false);
    m_icloudHttp = std::make_unique<HttpSession>();
    m_icloudSession = ICloudSession();
    m_icloudAuth = std::make_unique<ICloudAuth>(*m_icloudHttp, m_icloudSession);
    setStatus(*m_icloudStatus, tr("Checking Apple ID and password ..."), false);
    setBusy(true);
    const ICloudAuth::Result result = m_icloudAuth->signIn(m_appleId->text().trimmed(), m_applePassword->text());
    setBusy(false);
    if (result == ICloudAuth::Result::Success) {
        finishICloud();
        return;
    }
    if (result == ICloudAuth::Result::NeedsCode) {
        m_codePending = true;
        m_requestCodeButton->setText(tr("Request New Code"));
        const QString target = m_icloudAuth->smsTarget();
        m_smsButton->setVisible(!target.isEmpty());
        m_smsButton->setText(tr("Send Code by SMS to %1").arg(target));
        setStatus(*m_icloudStatus, tr("Enter the code shown on your Apple device and click \"Sign In\". "
                                      "No code? Have it sent by SMS."), false);
        m_code->clear();
        m_code->setFocus();
        return;
    }
    setStatus(*m_icloudStatus, m_icloudAuth->errorString(), true);
}

// Has the code sent by SMS.
void SettingsPage::onICloudSendSms()
{
    if (!m_icloudAuth || !m_codePending)
        return;
    setBusy(true);
    const bool sent = m_icloudAuth->requestSmsCode();
    setBusy(false);
    setStatus(*m_icloudStatus, sent ? tr("The code was sent by SMS.") : m_icloudAuth->errorString(), !sent);
}

// Second sign-in step: checks the entered two-factor code.
void SettingsPage::confirmICloudCode()
{
    setBusy(true);
    const ICloudAuth::Result result = m_icloudAuth->submitCode(m_code->text().trimmed());
    setBusy(false);
    if (result == ICloudAuth::Result::Success)
        finishICloud();
    else
        setStatus(*m_icloudStatus, m_icloudAuth->errorString(), true);
}

// Adds the signed-in iCloud account.
void SettingsPage::finishICloud()
{
    setBusy(true);
    const bool access = m_icloudAuth->requestPhotosAccess();
    setBusy(false);
    if (!access) {
        setStatus(*m_icloudStatus, m_icloudAuth->errorString(), true);
        return;
    }
    Account account;
    account.id = Account::generateId();
    account.type = Account::Type::ICloud;
    account.serverUrl = QStringLiteral("https://www.icloud.com");
    account.loginName = m_appleId->text().trimmed();
    account.name = m_icloudName->text().trimmed().isEmpty() ? QStringLiteral("iCloud") : m_icloudName->text().trimmed();
    account.position = int(m_store.accounts().size());
    ICloudSecret secret;
    secret.password = m_applePassword->text();
    secret.session = m_icloudSession;
    if (!secret.save(m_credentials, account.id) || !m_store.saveAccount(account)) {
        setStatus(*m_icloudStatus, tr("The account could not be saved."), true);
        return;
    }
    m_icloudAuth.reset();
    m_icloudHttp.reset();
    m_applePassword->clear();
    m_code->clear();
    m_codePending = false;
    m_smsButton->setVisible(false);
    m_requestCodeButton->setText(tr("Request Code"));
    m_stack->setCurrentWidget(m_listPage.get());
    reload();
    emit accountsChanged();
}

// Opens the folder picker for an account.
void SettingsPage::openPicker(const Account &account)
{
    m_pickerAccount = account;
    m_pickerIntro->setText(tr("Choose a folder of \"%1\" with photos and videos. Its sub-folders are shown too. "
                              "Double-click opens a folder. Without a folder the account shows no photos; you can also "
                              "add one later with \"Add Folder ...\".").arg(account.name));
    setStatus(*m_pickerStatus, QString(), false);
    m_stack->setCurrentWidget(m_pickerPage.get());
    loadPickerFolder(QStringLiteral("/"));
}

// Lists the sub-folders of a folder in the picker.
void SettingsPage::loadPickerFolder(const QString &path)
{
    setBusy(true);
    HttpSession http;
    WebDavClient dav(http, m_pickerAccount.serverUrl, m_pickerAccount.userId, m_pickerAccount.loginName,
                     m_credentials.loadPassword(m_pickerAccount.id));
    QList<DavEntry> entries;
    const bool ok = dav.list(path, entries);
    setBusy(false);
    if (!ok) {
        setStatus(*m_pickerStatus, dav.errorString(), true);
        return;
    }
    m_pickerPath = Account::normalizePath(path);
    QStringList names;
    for (const DavEntry &entry : entries) {
        if (entry.isDirectory && !entry.name().startsWith(QLatin1Char('.')))
            names.append(entry.name());
    }
    std::sort(names.begin(), names.end(), folderLess);
    m_pickerModel->setStringList(names);
    m_pickerPathLabel->setText(tr("Folder: %1").arg(m_pickerPath));
    m_pickerUpButton->setEnabled(m_pickerPath != QLatin1String("/"));
    setStatus(*m_pickerStatus, names.isEmpty() ? tr("This folder has no sub-folders.") : QString(), false);
}

// Opens the double-clicked folder.
void SettingsPage::onPickerEnter(const QModelIndex &index)
{
    if (index.isValid())
        loadPickerFolder(m_pickerPath + QLatin1Char('/') + index.data().toString());
}

// One folder up.
void SettingsPage::onPickerUp()
{
    loadPickerFolder(m_pickerPath.section(QLatin1Char('/'), 0, -2));
}

// Adds the selected (or current) folder to the account.
void SettingsPage::onPickerChoose()
{
    QString path = m_pickerPath;
    const QModelIndex index = m_pickerList->currentIndex();
    if (index.isValid() && m_pickerList->selectionModel()->isSelected(index))
        path = Account::normalizePath(m_pickerPath + QLatin1Char('/') + index.data().toString());
    Account account = m_store.account(m_pickerAccount.id);
    if (account.id.isEmpty())
        return;
    for (const PhotoFolder &folder : account.folders) {
        if (Account::normalizePath(folder.remotePath) == path) {
            setStatus(*m_pickerStatus, tr("This folder is already shown."), true);
            return;
        }
    }
    PhotoFolder folder;
    folder.remotePath = path;
    account.folders.append(folder);
    m_store.saveAccount(account);
    m_stack->setCurrentWidget(m_listPage.get());
    reload();
    emit accountsChanged();
}

// Stores the refresh interval.
void SettingsPage::onIntervalChanged(int minutes)
{
    AppSettings::setSyncIntervalMinutes(minutes);
}
