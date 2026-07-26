#include "mainwindow.h"

#include "version.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QPushButton>
#include <QSettings>
#include <QTextCodec>
#include <QTextCursor>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace {
const char kDefaultStaticAddress[] = "192.168.11.30";
const char kDefaultStaticMask[] = "255.255.255.0";

bool parseStrictIpv4(const QString &text, quint32 *value)
{
    const QStringList parts = text.trimmed().split(QLatin1Char('.'));
    if (parts.size() != 4)
        return false;

    quint32 result = 0;
    for (int i = 0; i < parts.size(); ++i) {
        const QString part = parts.at(i);
        if (part.isEmpty() || part.size() > 3)
            return false;
        for (int j = 0; j < part.size(); ++j) {
            if (part.at(j) < QLatin1Char('0') || part.at(j) > QLatin1Char('9'))
                return false;
        }
        bool ok = false;
        const uint octet = part.toUInt(&ok);
        if (!ok || octet > 255)
            return false;
        result = (result << 8) | octet;
    }

    if (value)
        *value = result;
    return true;
}

bool isUnicastAddress(quint32 address)
{
    const quint32 firstOctet = address >> 24;
    return firstOctet >= 1 && firstOctet <= 223 && firstOctet != 127;
}

bool parseSubnetMask(const QString &text, quint32 *mask, int *prefixLength)
{
    quint32 parsedMask = 0;
    if (!parseStrictIpv4(text, &parsedMask))
        return false;

    const quint32 invertedMask = ~parsedMask;
    if (parsedMask == 0 || parsedMask == 0xffffffffu
            || (invertedMask & (invertedMask + 1)) != 0) {
        return false;
    }

    int prefix = 0;
    quint32 bit = 0x80000000u;
    while ((parsedMask & bit) != 0) {
        ++prefix;
        bit >>= 1;
    }
    // 普通局域网主机配置至少需要两个可用地址。
    if (prefix < 1 || prefix > 30)
        return false;

    if (mask)
        *mask = parsedMask;
    if (prefixLength)
        *prefixLength = prefix;
    return true;
}

QString automaticMaskForAddress(const QString &text)
{
    quint32 address = 0;
    if (!parseStrictIpv4(text, &address) || !isUnicastAddress(address))
        return QString();

    const quint32 firstOctet = address >> 24;
    if (firstOctet <= 126)
        return QStringLiteral("255.0.0.0");
    if (firstOctet <= 191)
        return QStringLiteral("255.255.0.0");
    return QStringLiteral("255.255.255.0");
}

int maskPrefixLength(const QString &text)
{
    int prefix = 24;
    parseSubnetMask(text, 0, &prefix);
    return prefix;
}

QString validateStaticConfiguration(const QString &addressText,
                                    const QString &maskText,
                                    const QString &gatewayText)
{
    quint32 address = 0;
    if (!parseStrictIpv4(addressText, &address) || !isUnicastAddress(address)) {
        return QStringLiteral(
            "IP 地址格式无效。请输入四段十进制 IPv4 地址，例如 192.168.11.30。");
    }

    quint32 mask = 0;
    int prefix = 0;
    if (!parseSubnetMask(maskText, &mask, &prefix)) {
        return QStringLiteral(
            "子网掩码无效。掩码中的二进制 1 必须连续，并应处于 /1 到 /30 之间。");
    }

    const quint32 network = address & mask;
    const quint32 broadcast = network | ~mask;
    if (address == network) {
        return QStringLiteral("IP 地址不能是当前子网的网络地址。");
    }
    if (address == broadcast) {
        return QStringLiteral("IP 地址不能是当前子网的广播地址。");
    }

    const QString trimmedGateway = gatewayText.trimmed();
    if (trimmedGateway.isEmpty())
        return QString();

    quint32 gateway = 0;
    if (!parseStrictIpv4(trimmedGateway, &gateway) || !isUnicastAddress(gateway)) {
        return QStringLiteral("默认网关格式无效，请输入有效的 IPv4 地址或留空。");
    }
    if (gateway == address)
        return QStringLiteral("默认网关不能与本机 IP 地址相同。");
    if ((gateway & mask) != network) {
        return QStringLiteral("默认网关必须与本机 IP 地址位于同一子网。");
    }
    if (gateway == network || gateway == broadcast) {
        return QStringLiteral("默认网关不能是当前子网的网络地址或广播地址。");
    }

    return QString();
}

bool isValidPingTarget(const QString &text)
{
    const QString target = text.trimmed();
    if (target.isEmpty() || target.size() > 253)
        return false;

    quint32 address = 0;
    if (parseStrictIpv4(target, &address))
        return true;

    bool numericLike = true;
    for (int i = 0; i < target.size(); ++i) {
        const QChar character = target.at(i);
        if ((character < QLatin1Char('0') || character > QLatin1Char('9'))
                && character != QLatin1Char('.')) {
            numericLike = false;
            break;
        }
    }
    if (numericLike)
        return false;

    const QStringList labels = target.split(QLatin1Char('.'));
    for (int i = 0; i < labels.size(); ++i) {
        const QString label = labels.at(i);
        if (label.isEmpty() || label.size() > 63
                || label.startsWith(QLatin1Char('-'))
                || label.endsWith(QLatin1Char('-'))) {
            return false;
        }
        for (int j = 0; j < label.size(); ++j) {
            const QChar character = label.at(j);
            const bool isAsciiLetter =
                (character >= QLatin1Char('a') && character <= QLatin1Char('z'))
                || (character >= QLatin1Char('A') && character <= QLatin1Char('Z'));
            const bool isDigit =
                character >= QLatin1Char('0') && character <= QLatin1Char('9');
            if (!isAsciiLetter && !isDigit && character != QLatin1Char('-'))
                return false;
        }
    }
    return true;
}
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      m_adapterCombo(0),
      m_addressLabel(0),
      m_statusLabel(0),
      m_refreshButton(0),
      m_configButton(0),
      m_dhcpButton(0),
      m_staticButton(0),
      m_pingTargetEdit(0),
      m_pingButton(0),
      m_logEdit(0),
      m_process(new QProcess(this)),
      m_pingProcess(new QProcess(this)),
      m_requiredCommandFailed(false)
{
    buildUi();
    connect(m_process, SIGNAL(finished(int,QProcess::ExitStatus)),
            this, SLOT(commandFinished(int,QProcess::ExitStatus)));
    connect(m_pingProcess, SIGNAL(finished(int,QProcess::ExitStatus)),
            this, SLOT(pingFinished(int,QProcess::ExitStatus)));
    connect(m_pingProcess, SIGNAL(error(QProcess::ProcessError)),
            this, SLOT(pingProcessError(QProcess::ProcessError)));
    refreshAdapters();
}

void MainWindow::buildUi()
{
    setWindowTitle(
        QStringLiteral("IP 切换器 %1")
            .arg(QLatin1String(IPSWITCHER_VERSION_STR)));
    setMinimumSize(560, 470);

    QWidget *central = new QWidget(this);
    QVBoxLayout *root = new QVBoxLayout(central);
    root->setContentsMargins(24, 22, 24, 22);
    root->setSpacing(14);

    QLabel *title = new QLabel(QStringLiteral("网络模式切换"), central);
    QFont titleFont = title->font();
    titleFont.setPointSize(17);
    titleFont.setBold(true);
    title->setFont(titleFont);
    root->addWidget(title);

    QLabel *hint = new QLabel(
        QStringLiteral("选择要配置的网卡，然后切换外网 DHCP 或内网静态地址。"),
        central);
    hint->setStyleSheet(QStringLiteral("color: #666;"));
    root->addWidget(hint);

    QHBoxLayout *adapterRow = new QHBoxLayout;
    QLabel *adapterLabel = new QLabel(QStringLiteral("网卡："), central);
    m_adapterCombo = new QComboBox(central);
    m_refreshButton = new QPushButton(QStringLiteral("刷新"), central);
    m_configButton = new QPushButton(QStringLiteral("设置内网 IP"), central);
    adapterRow->addWidget(adapterLabel);
    adapterRow->addWidget(m_adapterCombo, 1);
    adapterRow->addWidget(m_refreshButton);
    adapterRow->addWidget(m_configButton);
    root->addLayout(adapterRow);

    m_addressLabel = new QLabel(central);
    m_addressLabel->setWordWrap(true);
    m_addressLabel->setStyleSheet(
        QStringLiteral("background: #f5f6f8; border-radius: 6px; padding: 10px;"));
    root->addWidget(m_addressLabel);

    QHBoxLayout *buttonRow = new QHBoxLayout;
    buttonRow->setSpacing(12);
    m_dhcpButton = new QPushButton(QStringLiteral("外网连接\n自动获取 IP（DHCP）"), central);
    m_staticButton = new QPushButton(central);
    updateStaticButtonText();
    m_dhcpButton->setMinimumHeight(72);
    m_staticButton->setMinimumHeight(72);
    m_dhcpButton->setStyleSheet(
        QStringLiteral("QPushButton { background: #1677ff; color: white; "
                       "border: 0; border-radius: 7px; font-size: 14px; }"
                       "QPushButton:hover { background: #4096ff; }"
                       "QPushButton:disabled { background: #a8c8ef; }"));
    m_staticButton->setStyleSheet(
        QStringLiteral("QPushButton { background: #18a058; color: white; "
                       "border: 0; border-radius: 7px; font-size: 14px; }"
                       "QPushButton:hover { background: #36ad6a; }"
                       "QPushButton:disabled { background: #a8d9bd; }"));
    buttonRow->addWidget(m_dhcpButton);
    buttonRow->addWidget(m_staticButton);
    root->addLayout(buttonRow);

    QHBoxLayout *pingRow = new QHBoxLayout;
    QLabel *pingLabel = new QLabel(QStringLiteral("连通性测试："), central);
    m_pingTargetEdit = new QLineEdit(
        QSettings().value(QStringLiteral("pingTarget"),
                          QStringLiteral("8.8.8.8")).toString(),
        central);
    m_pingTargetEdit->setPlaceholderText(
        QStringLiteral("输入 IPv4 地址或主机名"));
    m_pingButton = new QPushButton(QStringLiteral("Ping"), central);
    m_pingButton->setMinimumWidth(76);
    pingRow->addWidget(pingLabel);
    pingRow->addWidget(m_pingTargetEdit, 1);
    pingRow->addWidget(m_pingButton);
    root->addLayout(pingRow);

    m_statusLabel = new QLabel(QStringLiteral("就绪"), central);
    m_statusLabel->setStyleSheet(QStringLiteral("font-weight: bold; color: #333;"));
    root->addWidget(m_statusLabel);

    m_logEdit = new QTextEdit(central);
    m_logEdit->setReadOnly(true);
    m_logEdit->setPlaceholderText(QStringLiteral("操作记录"));
    m_logEdit->setMaximumHeight(150);
    root->addWidget(m_logEdit);

    QHBoxLayout *footerRow = new QHBoxLayout;
    QLabel *adminHint = new QLabel(
        QStringLiteral("提示：修改网络配置需要管理员权限，程序启动时会请求授权。"),
        central);
    adminHint->setStyleSheet(QStringLiteral("color: #888; font-size: 11px;"));
    QPushButton *aboutButton = new QPushButton(QStringLiteral("关于"), central);
    aboutButton->setFlat(true);
    aboutButton->setCursor(Qt::PointingHandCursor);
    aboutButton->setStyleSheet(
        QStringLiteral("QPushButton { color: #1677ff; border: 0; padding: 2px; }"
                       "QPushButton:hover { text-decoration: underline; }"));
    footerRow->addWidget(adminHint);
    footerRow->addStretch();
    footerRow->addWidget(aboutButton);
    root->addLayout(footerRow);

    setCentralWidget(central);

    connect(m_refreshButton, SIGNAL(clicked()), this, SLOT(refreshAdapters()));
    connect(m_configButton, SIGNAL(clicked()), this, SLOT(configureStaticAddress()));
    connect(m_dhcpButton, SIGNAL(clicked()), this, SLOT(switchToDhcp()));
    connect(m_staticButton, SIGNAL(clicked()), this, SLOT(switchToStatic()));
    connect(m_pingButton, SIGNAL(clicked()), this, SLOT(startPing()));
    connect(m_pingTargetEdit, SIGNAL(returnPressed()), this, SLOT(startPing()));
    connect(aboutButton, SIGNAL(clicked()), this, SLOT(showAbout()));
    connect(m_adapterCombo, SIGNAL(currentIndexChanged(int)),
            this, SLOT(updateAddressDisplay()));
}

void MainWindow::showAbout()
{
    QMessageBox::about(
        this,
        QStringLiteral("关于 IP 切换器"),
        QStringLiteral(
            "<h3>IP 切换器</h3>"
            "<p>版本 %1</p>"
            "<p>Windows 网络 IP 切换与连通性测试工具。</p>"
            "<p>Copyright &#169; 2026 吴凯 (Wu Kai).<br>"
            "All rights reserved.</p>")
            .arg(QLatin1String(IPSWITCHER_VERSION_STR)));
}

QString MainWindow::staticAddress() const
{
    const QString savedAddress = QSettings()
        .value(QStringLiteral("staticAddress"),
               QLatin1String(kDefaultStaticAddress))
        .toString()
        .trimmed();
    quint32 parsedAddress = 0;
    if (parseStrictIpv4(savedAddress, &parsedAddress)
            && isUnicastAddress(parsedAddress)) {
        return savedAddress;
    }
    return QLatin1String(kDefaultStaticAddress);
}

QString MainWindow::staticMask() const
{
    QSettings settings;
    QString defaultMask = automaticMaskForAddress(staticAddress());
    if (defaultMask.isEmpty())
        defaultMask = QLatin1String(kDefaultStaticMask);
    const QString savedMask = settings
        .value(QStringLiteral("staticMask"),
               defaultMask)
        .toString()
        .trimmed();
    if (parseSubnetMask(savedMask, 0, 0))
        return savedMask;
    return QLatin1String(kDefaultStaticMask);
}

QString MainWindow::staticGateway() const
{
    const QString savedGateway = QSettings()
        .value(QStringLiteral("staticGateway"))
        .toString()
        .trimmed();
    if (savedGateway.isEmpty())
        return QString();

    quint32 gateway = 0;
    if (parseStrictIpv4(savedGateway, &gateway) && isUnicastAddress(gateway))
        return savedGateway;
    return QString();
}

void MainWindow::updateStaticButtonText()
{
    if (m_staticButton) {
        const QString gateway = staticGateway();
        const QString detail = gateway.isEmpty()
            ? QStringLiteral("%1 / %2（无网关）")
                  .arg(staticAddress())
                  .arg(maskPrefixLength(staticMask()))
            : QStringLiteral("%1 / %2  网关 %3")
                  .arg(staticAddress())
                  .arg(maskPrefixLength(staticMask()))
                  .arg(gateway);
        m_staticButton->setText(QStringLiteral("内网连接\n%1").arg(detail));
    }
}

void MainWindow::configureStaticAddress()
{
    bool automaticMask =
        staticMask() == automaticMaskForAddress(staticAddress());
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("内网 IPv4 设置"));
    dialog.setMinimumWidth(410);

    QVBoxLayout *root = new QVBoxLayout(&dialog);
    QFormLayout *form = new QFormLayout;
    QLineEdit *addressEdit = new QLineEdit(staticAddress(), &dialog);
    QLineEdit *maskEdit = new QLineEdit(staticMask(), &dialog);
    QLineEdit *gatewayEdit = new QLineEdit(staticGateway(), &dialog);
    addressEdit->setPlaceholderText(QStringLiteral("例如 192.168.11.30"));
    maskEdit->setPlaceholderText(QStringLiteral("例如 255.255.255.0"));
    gatewayEdit->setPlaceholderText(QStringLiteral("可留空，例如 192.168.11.1"));
    form->addRow(QStringLiteral("IP 地址："), addressEdit);
    form->addRow(QStringLiteral("子网掩码："), maskEdit);
    form->addRow(QStringLiteral("默认网关："), gatewayEdit);
    root->addLayout(form);

    QLabel *hint = new QLabel(
        QStringLiteral("输入 IP 地址时会自动建议子网掩码；手动修改掩码后将保留你的输入。"
                       "\n默认网关可以留空，留空时不会创建默认路由。"),
        &dialog);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #777;"));
    root->addWidget(hint);

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel,
        Qt::Horizontal,
        &dialog);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    root->addWidget(buttons);

    connect(buttons, SIGNAL(accepted()), &dialog, SLOT(accept()));
    connect(buttons, SIGNAL(rejected()), &dialog, SLOT(reject()));
    connect(maskEdit, &QLineEdit::textEdited,
            [&automaticMask](const QString &) { automaticMask = false; });
    connect(addressEdit, &QLineEdit::textEdited,
            [maskEdit, &automaticMask](const QString &text) {
                const QString suggestedMask = automaticMaskForAddress(text);
                if (!suggestedMask.isEmpty()
                        && (automaticMask || maskEdit->text().trimmed().isEmpty())) {
                    maskEdit->setText(suggestedMask);
                    automaticMask = true;
                }
            });

    while (dialog.exec() == QDialog::Accepted) {
        const QString address = addressEdit->text().trimmed();
        const QString mask = maskEdit->text().trimmed();
        const QString gateway = gatewayEdit->text().trimmed();
        const QString error =
            validateStaticConfiguration(address, mask, gateway);
        if (!error.isEmpty()) {
            QMessageBox::warning(
                &dialog, QStringLiteral("网络配置无效"), error);
            continue;
        }

        QSettings settings;
        settings.setValue(QStringLiteral("staticAddress"), address);
        settings.setValue(QStringLiteral("staticMask"), mask);
        settings.setValue(QStringLiteral("staticGateway"), gateway);
        updateStaticButtonText();
        const int prefix = maskPrefixLength(mask);
        const QString gatewayDisplay = gateway.isEmpty()
            ? QStringLiteral("无")
            : gateway;
        m_statusLabel->setText(
            QStringLiteral("内网配置已保存：%1/%2，网关 %3。")
                .arg(address)
                .arg(prefix)
                .arg(gatewayDisplay));
        m_statusLabel->setStyleSheet(
            QStringLiteral("font-weight: bold; color: #17823b;"));
        appendLog(
            QStringLiteral("内网配置已更新：IP %1，掩码 %2，网关 %3")
                .arg(address, mask, gatewayDisplay));
        break;
    }
}

void MainWindow::refreshAdapters()
{
    const QString previous = m_adapterCombo->currentData().toString();
    m_adapterCombo->blockSignals(true);
    m_adapterCombo->clear();

    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (int i = 0; i < interfaces.size(); ++i) {
        const QNetworkInterface &interface = interfaces.at(i);
        if (!interface.isValid())
            continue;
        if (interface.flags().testFlag(QNetworkInterface::IsLoopBack))
            continue;

        const QString alias = interface.humanReadableName();
        if (alias.trimmed().isEmpty())
            continue;

        QString label = alias;
        if (!interface.flags().testFlag(QNetworkInterface::IsUp))
            label += QStringLiteral("（未连接）");
        m_adapterCombo->addItem(label, alias);
    }

    int restoreIndex = m_adapterCombo->findData(previous);
    if (restoreIndex < 0) {
        QSettings settings;
        restoreIndex = m_adapterCombo->findData(
            settings.value(QStringLiteral("lastAdapter")).toString());
    }
    if (restoreIndex >= 0)
        m_adapterCombo->setCurrentIndex(restoreIndex);

    m_adapterCombo->blockSignals(false);
    updateAddressDisplay();
    setBusy(false);
}

void MainWindow::updateAddressDisplay()
{
    const QString alias = selectedAdapter();
    if (alias.isEmpty()) {
        m_addressLabel->setText(QStringLiteral("未发现可用网卡。"));
        return;
    }

    QStringList ipv4Addresses;
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (int i = 0; i < interfaces.size(); ++i) {
        const QNetworkInterface &interface = interfaces.at(i);
        if (interface.humanReadableName() != alias)
            continue;
        const QList<QNetworkAddressEntry> entries = interface.addressEntries();
        for (int j = 0; j < entries.size(); ++j) {
            const QHostAddress address = entries.at(j).ip();
            if (address.protocol() == QAbstractSocket::IPv4Protocol) {
                ipv4Addresses << QStringLiteral("%1 / %2")
                                     .arg(address.toString())
                                     .arg(entries.at(j).prefixLength());
            }
        }
    }

    const QString addressText = ipv4Addresses.isEmpty()
        ? QStringLiteral("暂无 IPv4 地址")
        : ipv4Addresses.join(QStringLiteral("，"));
    m_addressLabel->setText(
        QStringLiteral("当前 IPv4：%1").arg(addressText));
}

QString MainWindow::selectedAdapter() const
{
    return m_adapterCombo->currentData().toString();
}

void MainWindow::switchToDhcp()
{
    const QString adapter = selectedAdapter();
    if (adapter.isEmpty())
        return;

    QSettings().setValue(QStringLiteral("lastAdapter"), adapter);
    QList<Command> commands;
    commands << Command{
        QStringLiteral("将 IPv4 地址设置为 DHCP"),
        QStringList() << QStringLiteral("interface") << QStringLiteral("ipv4")
                      << QStringLiteral("set") << QStringLiteral("address")
                      << QStringLiteral("name=%1").arg(adapter)
                      << QStringLiteral("source=dhcp"),
        true
    };
    commands << Command{
        QStringLiteral("将 DNS 设置为 DHCP"),
        QStringList() << QStringLiteral("interface") << QStringLiteral("ipv4")
                      << QStringLiteral("set") << QStringLiteral("dnsservers")
                      << QStringLiteral("name=%1").arg(adapter)
                      << QStringLiteral("source=dhcp"),
        true
    };
    startCommands(commands, QStringLiteral("已切换为外网 DHCP 模式。"));
}

void MainWindow::switchToStatic()
{
    const QString adapter = selectedAdapter();
    if (adapter.isEmpty())
        return;

    const QString address = staticAddress();
    const QString mask = staticMask();
    const QString gateway = staticGateway();
    const QString configurationError =
        validateStaticConfiguration(address, mask, gateway);
    if (!configurationError.isEmpty()) {
        QMessageBox::warning(
            this,
            QStringLiteral("内网配置无效"),
            configurationError
                + QStringLiteral("\n\n请先点击“设置内网 IP”修正配置。"));
        return;
    }
    const QString gatewayArgument = gateway.isEmpty()
        ? QStringLiteral("gateway=none")
        : QStringLiteral("gateway=%1").arg(gateway);
    QSettings().setValue(QStringLiteral("lastAdapter"), adapter);
    QStringList staticArguments;
    staticArguments << QStringLiteral("interface") << QStringLiteral("ipv4")
                    << QStringLiteral("set") << QStringLiteral("address")
                    << QStringLiteral("name=%1").arg(adapter)
                    << QStringLiteral("source=static")
                    << QStringLiteral("address=%1").arg(address)
                    << QStringLiteral("mask=%1").arg(mask)
                    << gatewayArgument;
    if (!gateway.isEmpty())
        staticArguments << QStringLiteral("gwmetric=1");
    staticArguments << QStringLiteral("store=persistent");

    QList<Command> commands;
    commands << Command{
        QStringLiteral("设置内网静态 IPv4 地址"),
        staticArguments,
        true
    };
    const QString gatewayDisplay = gateway.isEmpty()
        ? QStringLiteral("无")
        : gateway;
    startCommands(
        commands,
        QStringLiteral("已切换为内网静态模式：%1/%2，网关 %3。")
            .arg(address)
            .arg(maskPrefixLength(mask))
            .arg(gatewayDisplay));
}

void MainWindow::startPing()
{
    if (m_pingProcess->state() != QProcess::NotRunning
            || m_process->state() != QProcess::NotRunning) {
        return;
    }

    const QString target = m_pingTargetEdit->text().trimmed();
    if (!isValidPingTarget(target)) {
        QMessageBox::warning(
            this,
            QStringLiteral("测试目标无效"),
            QStringLiteral(
                "请输入有效的 IPv4 地址或主机名，例如 192.168.11.1、"
                "8.8.8.8 或 example.com。"));
        return;
    }

    m_pingTargetEdit->setText(target);
    QSettings().setValue(QStringLiteral("pingTarget"), target);
    appendLog(QStringLiteral("开始 Ping %1（4 次，超时 1000 ms）").arg(target));
    m_statusLabel->setText(
        QStringLiteral("正在测试 %1 的网络连通性…").arg(target));
    m_statusLabel->setStyleSheet(
        QStringLiteral("font-weight: bold; color: #1677ff;"));

    m_pingProcess->start(
        QStringLiteral("ping.exe"),
        QStringList() << QStringLiteral("-4")
                      << QStringLiteral("-n") << QStringLiteral("4")
                      << QStringLiteral("-w") << QStringLiteral("1000")
                      << target);
    setBusy(true);
}

void MainWindow::pingFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    const QByteArray rawOutput = m_pingProcess->readAllStandardOutput()
                               + m_pingProcess->readAllStandardError();
    QTextCodec *codec = QTextCodec::codecForLocale();
    const QString output = codec->toUnicode(rawOutput).trimmed();
    if (!output.isEmpty())
        appendLog(QStringLiteral("Ping 结果：\n%1").arg(output));

    const bool successful =
        exitStatus == QProcess::NormalExit && exitCode == 0;
    if (successful) {
        m_statusLabel->setText(QStringLiteral("Ping 成功，目标可以到达。"));
        m_statusLabel->setStyleSheet(
            QStringLiteral("font-weight: bold; color: #17823b;"));
    } else {
        m_statusLabel->setText(
            QStringLiteral("Ping 未成功，目标不可达或请求已超时。"));
        m_statusLabel->setStyleSheet(
            QStringLiteral("font-weight: bold; color: #d03050;"));
    }
    setBusy(false);
}

void MainWindow::pingProcessError(QProcess::ProcessError error)
{
    if (error != QProcess::FailedToStart)
        return;

    m_statusLabel->setText(QStringLiteral("无法启动 Windows Ping 工具。"));
    m_statusLabel->setStyleSheet(
        QStringLiteral("font-weight: bold; color: #d03050;"));
    appendLog(QStringLiteral("Ping 启动失败：找不到 ping.exe 或无法执行。"));
    setBusy(false);
}

void MainWindow::startCommands(const QList<Command> &commands,
                               const QString &successMessage)
{
    if (m_process->state() != QProcess::NotRunning)
        return;

    m_pendingCommands = commands;
    m_successMessage = successMessage;
    m_requiredCommandFailed = false;
    setBusy(true);
    startNextCommand();
}

void MainWindow::startNextCommand()
{
    if (m_pendingCommands.isEmpty()) {
        setBusy(false);
        if (!m_requiredCommandFailed) {
            m_statusLabel->setText(m_successMessage);
            m_statusLabel->setStyleSheet(
                QStringLiteral("font-weight: bold; color: #17823b;"));
            appendLog(m_successMessage);
        }
        QTimer::singleShot(1000, this, SLOT(refreshAdapters()));
        return;
    }

    const Command command = m_pendingCommands.takeFirst();
    m_process->setProperty("description", command.description);
    m_process->setProperty("required", command.required);
    m_statusLabel->setText(QStringLiteral("正在%1…").arg(command.description));
    m_statusLabel->setStyleSheet(
        QStringLiteral("font-weight: bold; color: #1677ff;"));
    appendLog(QStringLiteral("开始：%1").arg(command.description));
    m_process->start(QStringLiteral("netsh.exe"), command.arguments);
}

void MainWindow::commandFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    const QString description = m_process->property("description").toString();
    const bool required = m_process->property("required").toBool();
    const QByteArray rawOutput = m_process->readAllStandardOutput()
                               + m_process->readAllStandardError();
    QTextCodec *codec = QTextCodec::codecForLocale();
    const QString output = codec->toUnicode(rawOutput).trimmed();

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        if (required)
            m_requiredCommandFailed = true;
        appendLog(QStringLiteral("失败：%1%2")
                      .arg(description,
                           output.isEmpty() ? QString()
                                            : QStringLiteral(" — %1").arg(output)));
        if (required) {
            m_pendingCommands.clear();
            setBusy(false);
            m_statusLabel->setText(QStringLiteral("切换失败，请查看操作记录。"));
            m_statusLabel->setStyleSheet(
                QStringLiteral("font-weight: bold; color: #d03050;"));
            QMessageBox::critical(
                this,
                QStringLiteral("网络配置失败"),
                QStringLiteral("%1失败。\n\n%2")
                    .arg(description,
                         output.isEmpty()
                             ? QStringLiteral("请确认程序拥有管理员权限，且所选网卡仍然存在。")
                             : output));
            return;
        }
    } else {
        appendLog(QStringLiteral("完成：%1").arg(description));
    }

    startNextCommand();
}

void MainWindow::setBusy(bool busy)
{
    const bool hasAdapter = m_adapterCombo->count() > 0;
    m_adapterCombo->setEnabled(!busy);
    m_refreshButton->setEnabled(!busy);
    m_configButton->setEnabled(!busy);
    m_dhcpButton->setEnabled(!busy && hasAdapter);
    m_staticButton->setEnabled(!busy && hasAdapter);
    m_pingTargetEdit->setEnabled(!busy);
    m_pingButton->setEnabled(!busy);
}

void MainWindow::appendLog(const QString &message)
{
    QTextCursor cursor = m_logEdit->textCursor();
    cursor.movePosition(QTextCursor::End);
    if (!m_logEdit->toPlainText().isEmpty())
        cursor.insertBlock();
    cursor.insertText(QStringLiteral("[%1] %2")
                          .arg(QDateTime::currentDateTime().toString(
                                   QStringLiteral("HH:mm:ss")),
                               message));
    m_logEdit->setTextCursor(cursor);
    m_logEdit->ensureCursorVisible();
}
