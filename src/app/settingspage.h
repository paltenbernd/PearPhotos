#ifndef SETTINGSPAGE_H
#define SETTINGSPAGE_H

#include "icloud/icloudauth.h"
#include "network/httpsession.h"
#include "network/loginflow.h"
#include "storage/credentialstore.h"
#include "storage/librarystore.h"
#include <QAbstractListModel>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringListModel>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>
#include <memory>

// The sources shown in the settings: name and kind (online Nextcloud, local folder, iCloud).
class AccountListModel : public QAbstractListModel
{
    Q_OBJECT
public:
    // Creates an empty model.
    explicit AccountListModel(QObject *parent = nullptr);

    // Replaces the accounts.
    void setAccounts(const QList<Account> &accounts);

    // The account in a row.
    Account accountAt(int row) const;

    // Number of rows.
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    // Text and symbol of a row.
    QVariant data(const QModelIndex &index, int role) const override;

private:
    QList<Account> m_accounts;
};

// The folders of one online Nextcloud account.
class FolderListModel : public QAbstractListModel
{
    Q_OBJECT
public:
    // Creates an empty model.
    explicit FolderListModel(QObject *parent = nullptr);

    // Replaces the folders.
    void setFolders(const QList<PhotoFolder> &folders);

    // Number of rows.
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    // Text and symbol of a row.
    QVariant data(const QModelIndex &index, int role) const override;

private:
    QList<PhotoFolder> m_folders;
};

// The settings page (shown inside the window, no second window) with the
// three kinds of sources, kept strictly apart:
// - "Nextcloud (online)": login in the browser or with an app password, then
//   choosing folders; everything goes over the network (WebDAV).
// - "Local Nextcloud folder": just a folder on this computer that the
//   Nextcloud desktop client keeps in sync - no account data.
// - "iCloud": Apple ID, password, two-factor code.
// Plus the refresh interval.
class SettingsPage : public QWidget
{
    Q_OBJECT
public:
    // Works on the index and the credential store.
    SettingsPage(LibraryStore &store, CredentialStore &credentials, QWidget *parent = nullptr);

    // Destroys the parts (layouts before the widgets they are set on).
    ~SettingsPage() override;

    // Shows the current accounts.
    void reload();

    // Adapts sizes after the display size changed.
    void updateFonts();

signals:
    // "Back to the photos".
    void backRequested();
    // An account or folder was added or removed.
    void accountsChanged();

private slots:
    // Account list.
    void onAddNextcloud();
    void onAddLocalFolder();
    void onAddICloud();
    void onRemove();
    // The answer to "Remove Account".
    void onRemoveAnswered();
    void onAccountSelected();
    // Folders of the selected Nextcloud account.
    void onAddFolder();
    void onRemoveFolder();
    // Nextcloud form.
    void onBrowserLogin();
    void onPollLogin();
    void onConnectNextcloud();
    // iCloud form.
    void onICloudSignIn();
    void onICloudRequestCode();
    void onICloudSendSms();
    // Folder picker.
    void onPickerEnter(const QModelIndex &index);
    void onPickerUp();
    void onPickerChoose();
    // Back to the list without adding.
    void onCancelForm();
    // Refresh interval.
    void onIntervalChanged(int minutes);

private:
    // Checks the Nextcloud credentials and adds the account; then the folder picker opens.
    void finishNextcloud(const QString &reportedServer, const QString &user, const QString &password);

    // First sign-in step: Apple ID and password; Apple then sends the code.
    void startICloudSignIn();

    // Second sign-in step: checks the entered two-factor code.
    void confirmICloudCode();

    // Adds the signed-in iCloud account.
    void finishICloud();

    // Opens the folder picker for an account.
    void openPicker(const Account &account);

    // Lists the sub-folders of the picker's current folder.
    void loadPickerFolder(const QString &path);

    // The selected account (empty id if none).
    Account selectedAccount() const;

    // Shows the folders of the selected account.
    void showFolders();

    // Shows a message under a form (red for errors).
    void setStatus(QLabel &label, const QString &text, bool error);

    // Enables or disables the forms while a request runs.
    void setBusy(bool busy);

    LibraryStore &m_store;
    CredentialStore &m_credentials;
    std::unique_ptr<QMessageBox> m_question; // "Remove Account" (shown with open())
    QString m_removeId;                      // the account it is about

    // network state of the running sign-ins
    std::unique_ptr<HttpSession> m_flowHttp;
    std::unique_ptr<LoginFlow> m_flow;
    QString m_flowServer;
    std::unique_ptr<QTimer> m_pollTimer;
    int m_pollCount = 0;
    std::unique_ptr<HttpSession> m_icloudHttp;
    ICloudSession m_icloudSession;
    std::unique_ptr<ICloudAuth> m_icloudAuth;
    bool m_codePending = false; // Apple waits for the two-factor code
    Account m_pickerAccount;
    QString m_pickerPath;

    std::unique_ptr<AccountListModel> m_accountModel;
    std::unique_ptr<FolderListModel> m_folderModel;
    std::unique_ptr<QStringListModel> m_pickerModel;

    // Members are destroyed in reverse order: parents are declared before their
    // children, widgets before the layouts set on them, leaf widgets last.
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QHBoxLayout> m_headerLayout;
    std::unique_ptr<QStackedWidget> m_stack;
    std::unique_ptr<QWidget> m_listPage;
    std::unique_ptr<QWidget> m_nextcloudPage;
    std::unique_ptr<QWidget> m_icloudPage;
    std::unique_ptr<QWidget> m_pickerPage;
    std::unique_ptr<QWidget> m_folderBox;
    std::unique_ptr<QVBoxLayout> m_listLayout;
    std::unique_ptr<QHBoxLayout> m_accountButtons;
    std::unique_ptr<QHBoxLayout> m_intervalLayout;
    std::unique_ptr<QVBoxLayout> m_folderLayout;
    std::unique_ptr<QHBoxLayout> m_folderButtons;
    std::unique_ptr<QVBoxLayout> m_nextcloudLayout;
    std::unique_ptr<QFormLayout> m_nextcloudForm;
    std::unique_ptr<QHBoxLayout> m_nextcloudButtons;
    std::unique_ptr<QVBoxLayout> m_icloudLayout;
    std::unique_ptr<QFormLayout> m_icloudForm;
    std::unique_ptr<QHBoxLayout> m_icloudButtons;
    std::unique_ptr<QVBoxLayout> m_pickerLayout;
    std::unique_ptr<QHBoxLayout> m_pickerButtons;

    std::unique_ptr<QToolButton> m_backButton;
    std::unique_ptr<QLabel> m_title;
    std::unique_ptr<QLabel> m_listHint;
    std::unique_ptr<QListView> m_accountList;
    std::unique_ptr<QPushButton> m_addNextcloudButton;
    std::unique_ptr<QPushButton> m_addLocalButton;
    std::unique_ptr<QPushButton> m_addICloudButton;
    std::unique_ptr<QPushButton> m_removeButton;
    std::unique_ptr<QLabel> m_intervalLabel;
    std::unique_ptr<QSpinBox> m_interval;

    std::unique_ptr<QLabel> m_folderTitle;
    std::unique_ptr<QListView> m_folderList;
    std::unique_ptr<QPushButton> m_addFolderButton;
    std::unique_ptr<QPushButton> m_removeFolderButton;

    std::unique_ptr<QLabel> m_nextcloudIntro;
    std::unique_ptr<QLineEdit> m_nextcloudName;
    std::unique_ptr<QLineEdit> m_nextcloudServer;
    std::unique_ptr<QPushButton> m_browserButton;
    std::unique_ptr<QLabel> m_orLabel;
    std::unique_ptr<QLineEdit> m_nextcloudUser;
    std::unique_ptr<QLineEdit> m_nextcloudPassword;
    std::unique_ptr<QLabel> m_nextcloudNextStep; // hint: the folder is chosen after connecting
    std::unique_ptr<QPushButton> m_connectButton;
    std::unique_ptr<QPushButton> m_nextcloudCancel;
    std::unique_ptr<QLabel> m_nextcloudStatus;

    std::unique_ptr<QLabel> m_icloudIntro;
    std::unique_ptr<QLineEdit> m_icloudName;
    std::unique_ptr<QLineEdit> m_appleId;
    std::unique_ptr<QLineEdit> m_applePassword;
    std::unique_ptr<QPushButton> m_signInButton;
    std::unique_ptr<QPushButton> m_icloudCancel;
    std::unique_ptr<QWidget> m_codeRow;
    std::unique_ptr<QHBoxLayout> m_codeRowLayout; // layout of m_codeRow: must die before it
    std::unique_ptr<QLineEdit> m_code;
    std::unique_ptr<QPushButton> m_requestCodeButton;
    std::unique_ptr<QPushButton> m_smsButton;
    std::unique_ptr<QLabel> m_icloudStatus;

    std::unique_ptr<QLabel> m_pickerIntro;
    std::unique_ptr<QLabel> m_pickerPathLabel;
    std::unique_ptr<QListView> m_pickerList;
    std::unique_ptr<QPushButton> m_pickerUpButton;
    std::unique_ptr<QPushButton> m_pickerCancel;
    std::unique_ptr<QPushButton> m_pickerChooseButton;
    std::unique_ptr<QLabel> m_pickerStatus;
};

#endif // SETTINGSPAGE_H
