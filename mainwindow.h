#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QProcess>
#include <QStringList>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTextEdit;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = 0);

private slots:
    void refreshAdapters();
    void configureStaticAddress();
    void switchToDhcp();
    void switchToStatic();
    void startPing();
    void pingFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void pingProcessError(QProcess::ProcessError error);
    void showAbout();
    void commandFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    struct Command {
        QString description;
        QStringList arguments;
        bool required;
    };

    void buildUi();
    void startCommands(const QList<Command> &commands, const QString &successMessage);
    void startNextCommand();
    void setBusy(bool busy);
    void updateAddressDisplay();
    void updateStaticButtonText();
    QString staticAddress() const;
    QString staticMask() const;
    QString staticGateway() const;
    QString selectedAdapter() const;
    void appendLog(const QString &message);

    QComboBox *m_adapterCombo;
    QLabel *m_addressLabel;
    QLabel *m_statusLabel;
    QPushButton *m_refreshButton;
    QPushButton *m_configButton;
    QPushButton *m_dhcpButton;
    QPushButton *m_staticButton;
    QLineEdit *m_pingTargetEdit;
    QPushButton *m_pingButton;
    QTextEdit *m_logEdit;
    QProcess *m_process;
    QProcess *m_pingProcess;
    QList<Command> m_pendingCommands;
    QString m_successMessage;
    bool m_requiredCommandFailed;
};

#endif // MAINWINDOW_H
