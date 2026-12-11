#include "avahi_publisher.h"
#include "commandparser.h"
#include "displaymanager.h"
#include "parameters.h"
#include "server.h"
#include "streamsocket.h"

#include <QCoreApplication>
#include <QSocketNotifier>

#ifndef NDEBUG
#include <QLoggingCategory>
#endif

#include <ctrack.hpp>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

namespace {

std::array sigFd = { -1, -1 };

/// Signal handler that writes a byte to the self-pipe to initiate shutdown.
void requestShutdown(const int sig)
{
    constexpr char byte = 1;
    constexpr auto size = checked_cast<ssize_t>(sizeof(byte));

    // write() and signal() are async-signal-safe; qApp->quit() is not.
    if (::write(sigFd[0], &byte, size) != size) {
        if (std::signal(sig, SIG_ERR) == SIG_ERR) {
            abort();
        }
    }

    // second Ctrl+C gets the default (hard) action
    if (std::signal(sig, SIG_DFL) == SIG_ERR) {
        abort();
    }
}

} // namespace

int main(int argc, char *argv[])
{
#ifndef NDEBUG
    QLoggingCategory::setFilterRules("*.debug=true");
#endif

    // Keep the server headless: all UI-facing work is performed by the client.
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("drming");
    QCoreApplication::setApplicationVersion("1.0");

    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sigFd.data()) != 0) {
        return EXIT_FAILURE;
    }

    QSocketNotifier sigNotifier(sigFd[1], QSocketNotifier::Read);
    QObject::connect(&sigNotifier, &QSocketNotifier::activated, [&sigNotifier] {
        char byte = 0;
        (void)::read(sigFd[1], &byte, sizeof(byte));
        sigNotifier.setEnabled(false);
        QCoreApplication::quit();
    });

    if (std::signal(SIGINT, requestShutdown) == SIG_ERR) {
        abort();
    }
    if (std::signal(SIGTERM, requestShutdown) == SIG_ERR) { // needed by systemd / containers
        abort();
    }

    switch (CommandParser().parseApp()) {
    case CommandParser::Failure:
        return EXIT_FAILURE;
    case CommandParser::Stop:
        return EXIT_SUCCESS;
    case CommandParser::Continue:
        break;
    }

    // The control server authenticates clients; the two stream sockets carry
    // audio and video and share the video session key.
    Server server{};
    StreamSocket videoSocket{};
    StreamSocket audioSocket{};

    DisplayManager manager(videoSocket);
    server.setClientsOwner(&manager);

    QObject::connect(&app, &QCoreApplication::aboutToQuit, &server, &Server::close);
    QObject::connect(&server, &Server::clientConnected, [&manager](NetworkClient *client) {
        // An error occurred.
        if (!manager.registerClient(client)) {
            // If registration failed, drop client
            // Rest of the clean up will be performed automatically.
            client->close();
        }
    });
    QObject::connect(&videoSocket, &StreamSocket::keyChanged, [&videoSocket, &audioSocket] {
        audioSocket.setKey(videoSocket.getKey(), videoSocket.getKeystamp());
    });

    if (!videoSocket.listen(
            Parameters::instance.serviceVideoIp,
            Parameters::instance.videoPort,
            Parameters::instance.serviceIface
        )) {
        return EXIT_FAILURE;
    }
    if (!audioSocket.listen(
            Parameters::instance.serviceAudioIp,
            Parameters::instance.audioPort,
            Parameters::instance.serviceIface
        )) {
        return EXIT_FAILURE;
    }
    audioSocket.setKey(videoSocket.getKey(), videoSocket.getKeystamp());

    if (!server.listen(
            Parameters::instance.serviceIp,
            Parameters::instance.serviceIp,
            checked_cast<quint16>(Parameters::instance.port)
        )) {
        return EXIT_FAILURE;
    }

    if (!Parameters::instance.advertise) {
        const auto publisher = new AvahiPublisher(
            Parameters::instance.serviceIface,
            Parameters::instance.serviceIp.protocol() == QAbstractSocket::IPv6Protocol,
            Parameters::instance.serviceName,
            checked_cast<uint16_t>(Parameters::instance.port),
            &app
        );
        publisher->start();
    }

    qInfo() << "Ready!";

    const auto ret_code = QCoreApplication::exec();

    try {
        ctrack::result_print();
    } catch (const std::exception &) {
    };

    return ret_code;
}
