#include "native.h"

#include <QDebug>
#include <QJniArray>
#include <QJniEnvironment>
#include <QJniObject>
#include <QTimeZone>

#include <ctrack.hpp>

#include "../../mdns.h"
#include "../../networkstatus.h"

#include "androidui.h"
#include "fileprovider.h"

namespace {
/// Tracks whether ctrack results have already been printed.
std::atomic_bool ctrackPrinted = false;
}

/// Wraps a Java helper for native access.
template<typename T>
class JavaProxy
{
public:
    /// Wraps the Java helper for native access.
    explicit JavaProxy(T &instance)
        : m_instance(instance)
    {}

    T &operator->()
    {
        return m_instance;
    }

    auto &object()
    {
        return m_instance.m_objectHelper;
    }

private:
    T &m_instance;
};

/// Releases native resources when the activity is destroyed.
static void onActivityDestroyed()
{

    if (ctrackPrinted.exchange(true)) {
        return;
    }

    qInfo().noquote() << QString::fromStdString(ctrack::result_as_string());
}

/// Forwards a newly discovered service to native code.
static void onServiceFound(JNIEnv *env, const jclass clazz, const jstring jname, const jstring jtype)
{
    Q_UNUSED(clazz);

    const char *name = env->GetStringUTFChars(jname, nullptr);
    const char *type = env->GetStringUTFChars(jtype, nullptr);

    Mdns::instance()->onServiceFound(QString::fromUtf8(name), QString::fromUtf8(type));

    env->ReleaseStringUTFChars(jname, name);
    env->ReleaseStringUTFChars(jtype, type);
}

/// Notifies native code that a discovered service disappeared.
static void onServiceLost(JNIEnv *env, const jclass clazz, const jstring jname, const jstring jip)
{
    Q_UNUSED(clazz);

    const char *name = env->GetStringUTFChars(jname, nullptr);
    const char *ip = env->GetStringUTFChars(jip, nullptr);

    Mdns::instance()->onServiceLost(QString::fromUtf8(name), QString::fromUtf8(ip));

    env->ReleaseStringUTFChars(jname, name);
    env->ReleaseStringUTFChars(jip, ip);
}

/// Forwards the resolved service address and port to native code.
static void onServiceResolved(
    JNIEnv *env,
    const jclass clazz,
    const jstring jname,
    const jstring jhost,
    const jstring jip,
    const jint port
)
{
    Q_UNUSED(clazz);

    const char *name = env->GetStringUTFChars(jname, nullptr);
    const char *ip = env->GetStringUTFChars(jip, nullptr);
    const char *host = env->GetStringUTFChars(jhost, nullptr);

    Mdns::instance()->onServiceResolved(QString::fromUtf8(name), QString::fromUtf8(host), QString::fromUtf8(ip), port);

    env->ReleaseStringUTFChars(jname, name);
    env->ReleaseStringUTFChars(jip, ip);
    env->ReleaseStringUTFChars(jhost, host);
}

/// Forwards connectivity changes to the native network state.
static void onConnectivityChanged(const JNIEnv *env, const jclass clazz, const jboolean connected)
{
    Q_UNUSED(env);
    Q_UNUSED(clazz);

    NetworkState::instance()->onConnectivityChanged(connected);
}

/// Imports the file selected by the Android picker.
static void onFileSelected(
    const JNIEnv *env,
    const jclass clazz,
    const jint operation,
    const jstring name,
    const jstring source
)
{
    Q_UNUSED(env);
    Q_UNUSED(clazz);

    if (auto *provider = dynamic_cast<Platform::FileProvider *>(FileProvider::instance())) {
        provider->completeFileImport(operation, QJniObject(name).toString(), QJniObject(source).toString());
    }
}

static void onBrightnessChanged(const JNIEnv *env, const jclass clazz, const jfloat brightness)
{
    Q_UNUSED(env);
    Q_UNUSED(clazz);

    Platform::AndroidUi::instance()->notifyBrightnessChanged(brightness);
}

/// Wraps the File Provider Java helper for native access.
template<>
class JavaProxy<Platform::FileProvider>
{
    using T = Platform::FileProvider;

public:
    /// Wraps the Java helper for native access.
    explicit JavaProxy(T &instance)
        : m_instance(instance)
    {}

    T &operator->()
    {
        return m_instance;
    }

    const T &operator->() const
    {
        return m_instance;
    }

    auto &object()
    {
        return m_instance.m_object;
    }

    [[nodiscard]] const auto &object() const
    {
        return m_instance.m_object;
    }

    /// Binds Java callbacks and accessors to native operations.
    void setup()
    {
        auto &instance = m_instance.m_object;
        m_instance.jServerCertsPath = [&instance]() -> QString {
            return instance.callObjectMethod<jstring>("getServerCertsPath").toString();
        };
        m_instance.jClientPath = [&instance]() -> QString {
            return instance.callObjectMethod<jstring>("getClientPath").toString();
        };
        m_instance.jClientCertName = [&instance]() -> QString {
            return instance.callObjectMethod<jstring>("getClientCertName").toString();
        };
        m_instance.jClientKeyName = [&instance]() -> QString {
            return instance.callObjectMethod<jstring>("getClientKeyName").toString();
        };

        m_instance.jServerCerts = [&instance]() -> FilesModel::MapType {
            FilesModel::MapType out{};
            const auto list = instance.callObjectMethod("getServerCerts", "()Ljava/util/List;");
            const jint size = list.callMethod<jint>("size");
            out.reserve(size);

            for (jint i = 0; i < size; ++i) {
                auto obj = list.callObjectMethod<jobject, jint>("get", static_cast<jint>(i));
                const long lastModified = obj.getField<jlong>("lastModified");
                const auto name = obj.getObjectField<jstring>("name").toString();

                out.append({ QDateTime::fromMSecsSinceEpoch(lastModified, QTimeZone::UTC), name, {} });
            }

            return out;
        };
        m_instance.jClients = [&instance]() -> FilesModel::MapType {
            const auto list = instance.callObjectMethod("getClients", "()Ljava/util/List;");
            const jint size = list.callMethod<jint>("size");
            FilesModel::MapType out{};
            out.reserve(size);

            for (jint i = 0; i < size; ++i) {
                const auto obj = list.callObjectMethod<jobject, jint>("get", static_cast<jint>(i));
                const long lastModified = obj.getField<jlong>("lastModified");
                const auto name = obj.getObjectField<jstring>("name").toString();
                const auto hasCert = obj.getField<jboolean>("hasCert");
                const auto hasKey = obj.getField<jboolean>("hasKey");

                out.append(
                    { QDateTime::fromMSecsSinceEpoch(lastModified, QTimeZone::UTC),
                        name,
                        { { "cert", hasCert }, { "key", hasKey } } }
                );
            }

            return out;
        };

        m_instance.jDeleteServerCert = [&instance](const QString &a) -> bool {
            const auto ja = QJniObject::fromString(a);
            return instance.callMethod<jboolean, jstring>("deleteServerCert", ja.object<jstring>());
        };
        m_instance.jDeleteClient = [&instance](const QString &a) -> bool {
            const auto ja = QJniObject::fromString(a);
            return instance.callMethod<jboolean, jstring>("deleteClient", ja.object<jstring>());
        };
        m_instance.jAddServerCert = [&instance](const QString &a) -> int {
            const auto ja = QJniObject::fromString(a);
            return instance.callMethod<jint, jstring>("addServerCert", ja.object<jstring>());
        };
        m_instance.jAddClientCert = [&instance](const QString &a, const QString &b) -> int {
            const auto ja = QJniObject::fromString(a), jb = QJniObject::fromString(b);
            return instance
                .callMethod<jint, jstring, jstring>("addClientCert", ja.object<jstring>(), jb.object<jstring>());
        };
        m_instance.jAddClientKey = [&instance](const QString &a, const QString &b) -> int {
            const auto ja = QJniObject::fromString(a), jb = QJniObject::fromString(b);
            return instance
                .callMethod<jint, jstring, jstring>("addClientKey", ja.object<jstring>(), jb.object<jstring>());
        };
        m_instance.jStartFilePicker = [&instance](int operation, const QString &name, const QString &mimeType) {
            const auto ja = QJniObject::fromString(name);
            const auto jb = QJniObject::fromString(mimeType);
            return instance.callMethod<jboolean>(
                "startFilePicker",
                "(ILjava/lang/String;Ljava/lang/String;)Z",
                operation,
                ja.object<jstring>(),
                jb.object<jstring>()
            );
        };

        m_instance.jClientCertData = [&instance](const QString &a) -> QByteArray {
            const auto ja = QJniObject::fromString(a);
            return QJniArray<jbyte>(instance.callObjectMethod<jbyte[]>("getClientCertData", ja.object<jstring>()))
                .toContainer();
        };
        m_instance.jClientKeyData = [&instance](const QString &a) -> QByteArray {
            const auto ja = QJniObject::fromString(a);
            return QJniArray<jbyte>(instance.callObjectMethod<jbyte[]>("getClientKeyData", ja.object<jstring>()))
                .toContainer();
        };

        m_instance.jTrustedCertsData = [&instance]() -> QList<QByteArray> {
            const auto list = QJniObject(instance.callObjectMethod("getTrustedCertsData", "()Ljava/util/ArrayList;"));
            const jint size = list.callMethod<jint>("size");
            QList<QByteArray> out{};
            out.reserve(size);

            for (jint i = 0; i < size; i++) {
                out.append(QJniArray<jbyte>(list.callObjectMethod("get", "(I)Ljava/lang/Object;", i)).toContainer());
            }

            return out;
        };

        m_instance.jUpdateClientEntry = [&instance](const QString &a, const QString &b) -> bool {
            const auto ja = QJniObject::fromString(a), jb = QJniObject::fromString(b);
            return instance.callMethod<jboolean, jstring, jstring>(
                "updateClientEntry",
                ja.object<jstring>(),
                jb.object<jstring>()
            );
        };
        m_instance.jValidClientEntries = [&instance]() -> QList<QString> {
            return QJniArray<jstring>(instance.callObjectMethod<jstring[]>("getValidClientEntries")).toContainer();
        };
    }

private:
    T &m_instance;
};

/// Registers JNI callbacks for mDNS discovery.
static bool registerNativeMethods_MdnsHelper(const QJniObject &m_javaHelper)
{
    const auto env = QJniEnvironment().jniEnv();
    if (!env) {
        return false;
    }

    // Get the class from the already-loaded object, not FindClass
    const auto clazz = env->GetObjectClass(m_javaHelper.object<jobject>());
    if (!clazz) {
        return false;
    }

    const std::vector<JNINativeMethod> methods = {
        { "nativeOnServiceFound", "(Ljava/lang/String;Ljava/lang/String;)V", reinterpret_cast<void *>(onServiceFound) },
        { "nativeOnServiceLost", "(Ljava/lang/String;Ljava/lang/String;)V", reinterpret_cast<void *>(onServiceLost) },
        { "nativeOnServiceResolved",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)V",
            reinterpret_cast<void *>(onServiceResolved) }
    };
    const auto regResult = env->RegisterNatives(clazz, methods.data(), static_cast<jint>(methods.size()));
    if (regResult != 0) {
        qWarning() << "Failed to register native methods for MdnsHelper:" << regResult;
        env->DeleteLocalRef(clazz);
        return false;
    }

    qDebug() << "Registered native methods for MdnsHelper";
    env->DeleteLocalRef(clazz);

    return true;
}

/// Registers the JNI connectivity callback.
static bool registerNativeMethods_NetworkHelper(const QJniObject &m_javaHelper)
{
    const auto env = QJniEnvironment().jniEnv();
    if (!env) {
        return false;
    }

    // Get the class from the already-loaded object, not FindClass
    const auto clazz = env->GetObjectClass(m_javaHelper.object<jobject>());
    if (!clazz) {
        return false;
    }

    const std::vector<JNINativeMethod> methods = {
        { "nativeOnConnectivityChanged", "(Z)V", reinterpret_cast<void *>(onConnectivityChanged) }
    };
    const auto regResult = env->RegisterNatives(clazz, methods.data(), static_cast<jint>(methods.size()));
    if (regResult != 0) {
        qWarning() << "Failed to register native methods for NetworkHelper:" << regResult;
        env->DeleteLocalRef(clazz);
        return false;
    }

    qDebug() << "Registered native methods for NetworkHelper";
    env->DeleteLocalRef(clazz);

    return true;
}

/// Registers JNI callbacks for file operations.
static bool registerNativeMethods_FileHelper(const QJniObject &m_javaHelper)
{
    const auto env = QJniEnvironment().jniEnv();
    if (!env) {
        return false;
    }

    // Get the class from the already-loaded object, not FindClass
    const auto clazz = env->GetObjectClass(m_javaHelper.object<jobject>());
    if (!clazz) {
        return false;
    }

    const std::vector<JNINativeMethod> methods = {
        { "nativeOnFileSelected",
            "(ILjava/lang/String;Ljava/lang/String;)V",
            reinterpret_cast<void *>(onFileSelected) }
    };
    const auto regResult = env->RegisterNatives(clazz, methods.data(), static_cast<jint>(methods.size()));
    if (regResult != 0) {
        qWarning() << "Failed to register native methods for FileHelper:" << regResult;
        env->DeleteLocalRef(clazz);
        return false;
    }

    qDebug() << "Registered native methods for FileHelper";
    env->DeleteLocalRef(clazz);

    return true;
}

/// Registers the JNI UI callback.
static bool registerNativeMethods_AndroidUi(const QJniObject &m_javaHelper)
{
    const auto env = QJniEnvironment().jniEnv();
    if (!env) {
        return false;
    }

    // Get the class from the already-loaded object, not FindClass
    const auto clazz = env->GetObjectClass(m_javaHelper.object<jobject>());
    if (!clazz) {
        return false;
    }

    const std::vector<JNINativeMethod> methods = {
        { "nativeOnBrightnessChanged", "(F)V", reinterpret_cast<void *>(onBrightnessChanged) }
    };
    const auto regResult = env->RegisterNatives(clazz, methods.data(), static_cast<jint>(methods.size()));
    if (regResult != 0) {
        qWarning() << "Failed to register native methods for AndroidUi:" << regResult;
        env->DeleteLocalRef(clazz);
        return false;
    }

    qDebug() << "Registered native methods for AndroidUi";
    env->DeleteLocalRef(clazz);

    return true;
}

bool createNativeObject_MdnsHelper(QJniObject &m_javaHelper)
{
    if (m_javaHelper.isValid()) {
        return true;
    }

    const auto activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "activity",
        "()Landroid/app/Activity;"
    );

    if (!activity.isValid()) {
        qWarning() << "Failed to get Android activity";
        return false;
    }

    m_javaHelper = QJniObject(
        "eu/n1coc4cola/drming/MdnsHelper",
        "(Landroid/content/Context;)V",
        activity.object<jobject>()
    );

    if (!m_javaHelper.isValid()) {
        qWarning() << "Failed to create MdnsHelper instance";
        return false;
    }

    // Register AFTER we have a live object, so GetObjectClass works
    if (!registerNativeMethods_MdnsHelper(m_javaHelper)) {
        qWarning() << "Failed to register native methods";
        return false;
    }

    return true;
}

bool createNativeObject_NetworkHelper(QJniObject &m_javaHelper)
{
    if (m_javaHelper.isValid()) {
        return true;
    }

    const auto activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "activity",
        "()Landroid/app/Activity;"
    );

    if (!activity.isValid()) {
        qWarning() << "Failed to get Android activity";
        return false;
    }

    m_javaHelper = QJniObject(
        "eu/n1coc4cola/drming/NetworkHelper",
        "(Landroid/content/Context;)V",
        activity.object<jobject>()
    );

    if (!m_javaHelper.isValid()) {
        qWarning() << "Failed to create NetworkHelper instance";
        return false;
    }

    // Register AFTER we have a live object, so GetObjectClass works
    if (!registerNativeMethods_NetworkHelper(m_javaHelper)) {
        qWarning() << "Failed to register native methods";
        return false;
    }

    return true;
}

bool createNativeObject_FileHelper(Platform::FileProvider &provider)
{
    JavaProxy proxy(provider);
    auto &m_javaHelper = proxy.object();

    if (m_javaHelper.isValid()) {
        return true;
    }

    const auto activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "activity",
        "()Landroid/app/Activity;"
    );

    if (!activity.isValid()) {
        qWarning() << "Failed to get Android activity";
        return false;
    }

    m_javaHelper = QJniObject(
        "eu/n1coc4cola/drming/FileHelper",
        "(Landroid/content/Context;)V",
        activity.object<jobject>()
    );

    if (!m_javaHelper.isValid()) {
        qWarning() << "Failed to create FileHelper instance";
        return false;
    }

    // Register AFTER we have a live object, so GetObjectClass works
    if (!registerNativeMethods_FileHelper(m_javaHelper)) {
        qWarning() << "Failed to register native methods";
        return false;
    }

    proxy.setup();

    return true;
}

bool createNativeObject_MulticastLockHelper(QJniObject &m_javaHelper)
{
    if (m_javaHelper.isValid()) {
        return true;
    }

    const auto activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "activity",
        "()Landroid/app/Activity;"
    );

    if (!activity.isValid()) {
        qWarning() << "Failed to get Android activity";
        return false;
    }

    m_javaHelper = QJniObject(
        "eu/n1coc4cola/drming/MulticastLockHelper",
        "(Landroid/content/Context;)V",
        activity.object<jobject>()
    );

    if (!m_javaHelper.isValid()) {
        qWarning() << "Failed to create MulticastLockHelper instance";
        return false;
    }

    return true;
}

bool createNativeObject_AndroidUi(QJniObject &m_javaHelper)
{
    if (m_javaHelper.isValid()) {
        return true;
    }

    const auto activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "activity",
        "()Landroid/app/Activity;"
    );

    if (!activity.isValid()) {
        qWarning() << "Failed to get Android activity";
        return false;
    }

    m_javaHelper = QJniObject(
        "eu/n1coc4cola/drming/AndroidUi",
        "(Landroid/content/Context;)V",
        activity.object<jobject>()
    );

    if (!m_javaHelper.isValid()) {
        qWarning() << "Failed to create AndroidUi instance";
        return false;
    }

    // Register AFTER we have a live object, so GetObjectClass works
    if (!registerNativeMethods_AndroidUi(m_javaHelper)) {
        qWarning() << "Failed to register native methods";
        return false;
    }

    return true;
}

bool registerNativeMethods_DrmingActivity()
{
    const auto env = QJniEnvironment().jniEnv();
    if (!env) {
        return false;
    }

    const auto activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "activity",
        "()Landroid/app/Activity;"
    );
    if (!activity.isValid()) {
        return false;
    }

    const auto clazz = env->GetObjectClass(activity.object<jobject>());
    if (!clazz) {
        return false;
    }

    const JNINativeMethod method{ "nativeOnActivityDestroyed", "()V", reinterpret_cast<void *>(onActivityDestroyed) };

    const auto result = env->RegisterNatives(clazz, &method, 1);
    env->DeleteLocalRef(clazz);

    if (result != 0) {
        qWarning() << "Failed to register DrmingActivity native methods:" << result;
        return false;
    }

    return true;
}
