#include "app/music/Login.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <chrono>
#include <optional>
#include <utility>

namespace Login {

    namespace {
        using Clock = std::chrono::steady_clock;
        using b_music_base_ncm::LoginProfile;

        constexpr auto QR_INTERVAL = std::chrono::seconds(2);
        constexpr auto SMS_COOLDOWN = std::chrono::seconds(60);
        constexpr int QR_EXPIRED = 800;
        constexpr int QR_WAITING = 801;
        constexpr int QR_SCANNED = 802;
        constexpr int QR_CONFIRMED = 803;
        constexpr int NEEDS_VERIFY = 8821;

        QrState qrState;
        std::string qrKey;
        std::shared_ptr<MusicApi::Client> qrClient;
        std::shared_ptr<MusicApi::Client> smsClient;
        int qrSerial = 0;
        bool checking = false;
        Clock::time_point nextCheck;
        bool working = false;
        bool smsSending = false;
        Clock::time_point smsUntil;
        std::string failure;
        LocalAccount local;
        int localSerial = 0;

        std::string messageOf(const b_music_base_ncm::Error& error) {
            return MusicApi::describe(error);
        }

        std::string messageOf(const b_music_base_ncm::LoginResult& result) {
            if (result.code == NEEDS_VERIFY) {
                return "需要安全验证，请改用扫码登录";
            }
            if (!result.message.empty()) {
                return result.message;
            }
            return "登录失败，请稍后重试";
        }

        std::string profileOf(MusicApi::Client& client, LoginProfile& profile) {
            auto status = client.get_login_status();
            if (!status) {
                return messageOf(status.error());
            }
            if (!status->is_login || status->user_id() <= 0) {
                return "登录失败，请重试";
            }
            profile = *status;
            return {};
        }

        void succeed(const LoginProfile& profile, bool imported, std::shared_ptr<MusicApi::Client> client) {
            stopQr();
            smsClient.reset();
            failure.clear();
            Account::saveCurrentSession();
            MusicApi::setClient(std::move(client));
            Account::signIn(profile, imported);
            Notices::add(Notices::Kind::Done, "已登录：" + profile.nickname(), 3000);
        }

        void attempt(std::function<std::string(MusicApi::Client&)> login, bool imported,
                     std::shared_ptr<MusicApi::Client> candidate = nullptr) {
            if (working) {
                return;
            }
            working = true;
            failure.clear();
            if (!candidate) {
                candidate = std::make_shared<MusicApi::Client>();
            }
            auto session = MusicApi::sessionId();
            MusicApi::post(
                    [login = std::move(login), imported, candidate,
                     session](MusicApi::Client&, std::stop_token) -> AsyncTasks::Continuation {
                        std::string error = login(*candidate);
                        LoginProfile profile;
                        if (error.empty()) {
                            error = profileOf(*candidate, profile);
                        }
                        return [error, profile, imported, candidate, session] {
                            working = false;
                            if (session != MusicApi::sessionId()) {
                                return;
                            }
                            if (!error.empty()) {
                                failure = error;
                                return;
                            }
                            succeed(profile, imported, candidate);
                        };
                    },
                    [](const std::string& message) -> AsyncTasks::Continuation {
                        return [message] {
                            working = false;
                            failure = message;
                        };
                    });
        }

        std::string loginError(const MusicApi::Result<b_music_base_ncm::LoginResult>& result) {
            if (!result) {
                return messageOf(result.error());
            }
            return result->is_success ? std::string() : messageOf(*result);
        }
    }

    const QrState& qr() {
        return qrState;
    }

    void startQr() {
        int serial = ++qrSerial;
        qrState = {QrStage::Loading, {}, {}, {}};
        qrKey.clear();
        checking = false;
        failure.clear();
        qrClient = std::make_shared<MusicApi::Client>();
        MusicApi::request<std::string>([client = qrClient](MusicApi::Client&) { return client->create_qrcode_key(); },
                                       [serial](MusicApi::Result<std::string> key) {
                                           if (serial != qrSerial) {
                                               return;
                                           }
                                           if (!key || key->empty()) {
                                               qrState.stage = QrStage::Failed;
                                               failure = key ? std::string("二维码加载失败") : messageOf(key.error());
                                               return;
                                           }
                                           qrKey = *key;
                                           qrState.link = MusicApi::Client::create_qrcode_link(qrKey);
                                           qrState.stage = QrStage::Waiting;
                                           nextCheck = Clock::now() + QR_INTERVAL;
                                       });
    }

    void stopQr() {
        ++qrSerial;
        qrClient.reset();
        qrKey.clear();
        qrState = {};
        checking = false;
    }

    void sendSms(const std::string& phone) {
        if (smsSending || smsCooldown() > 0) {
            return;
        }
        smsSending = true;
        failure.clear();
        smsClient = std::make_shared<MusicApi::Client>();
        MusicApi::request<b_music_base_ncm::SendSmsResult>(
                [phone, client = smsClient](MusicApi::Client&) { return client->send_sms(phone); },
                [](MusicApi::Result<b_music_base_ncm::SendSmsResult> result) {
                    smsSending = false;
                    if (!result) {
                        failure = messageOf(result.error());
                        return;
                    }
                    if (!result->is_success) {
                        failure = result->message.empty() ? std::string("验证码发送失败") : result->message;
                        return;
                    }
                    smsUntil = Clock::now() + SMS_COOLDOWN;
                    Notices::add(Notices::Kind::Info, "验证码已发送", 2500);
                });
    }

    bool sending() {
        return smsSending;
    }

    int smsCooldown() {
        auto left = std::chrono::duration_cast<std::chrono::seconds>(smsUntil - Clock::now()).count();
        return left > 0 ? (int) left + 1 : 0;
    }

    void withPassword(const std::string& phone, const std::string& password) {
        attempt(
                [phone, password](MusicApi::Client& client) {
                    return loginError(
                            client.login_with_phone(b_music_base_ncm::PhoneLoginType::Password, phone, password));
                },
                false);
    }

    void withCaptcha(const std::string& phone, const std::string& captcha) {
        attempt(
                [phone, captcha](MusicApi::Client& client) {
                    return loginError(
                            client.login_with_phone(b_music_base_ncm::PhoneLoginType::Captcha, phone, captcha));
                },
                false, smsClient);
    }

    void withEmail(const std::string& email, const std::string& password) {
        attempt([email,
                 password](MusicApi::Client& client) { return loginError(client.login_with_email(email, password)); },
                false);
    }

    bool canImport() {
#if defined(_WIN32) || defined(__APPLE__)
        return true;
#else
        return false;
#endif
    }

    const LocalAccount& localAccount() {
        return local;
    }

    void findLocalAccount() {
        int serial = ++localSerial;
        local = {};
        if (!canImport()) {
            return;
        }
        MusicApi::post(
                [serial](MusicApi::Client&, std::stop_token) -> AsyncTasks::Continuation {
                    MusicApi::Client probe;
                    LocalAccount found;
                    auto info = probe.import_local_client_session();
                    if (info && info->has_music_u) {
                        auto status = probe.get_login_status();
                        if (status && status->is_login && status->user_id() > 0) {
                            found = {true, status->nickname(), status->avatar_url()};
                        }
                    }
                    return [serial, found] {
                        if (serial == localSerial) {
                            local = found;
                        }
                    };
                },
                nullptr);
    }

    void importClient() {
        attempt(
                [](MusicApi::Client& client) -> std::string {
                    auto info = client.import_local_client_session();
                    if (!info || !info->has_music_u) {
                        return "没有找到已登录的网易云音乐客户端";
                    }
                    return {};
                },
                true);
    }

    bool busy() {
        return working;
    }

    const std::string& problem() {
        return failure;
    }

    void report(const std::string& message) {
        failure = message;
    }

    void clearProblem() {
        failure.clear();
    }

    void poll() {
        if (qrKey.empty() || checking || working || Clock::now() < nextCheck ||
            (qrState.stage != QrStage::Waiting && qrState.stage != QrStage::Scanned)) {
            return;
        }
        checking = true;
        int serial = qrSerial;
        std::string key = qrKey;
        MusicApi::post(
                [serial, key, client = qrClient](MusicApi::Client&, std::stop_token) -> AsyncTasks::Continuation {
                    auto status = client->check_qrcode_status(key);
                    LoginProfile profile;
                    std::string error;
                    if (status && status->code == QR_CONFIRMED) {
                        error = profileOf(*client, profile);
                    }
                    return [serial, status, profile, error, client] {
                        if (serial != qrSerial) {
                            return;
                        }
                        checking = false;
                        nextCheck = Clock::now() + QR_INTERVAL;
                        if (!status) {
                            return;
                        }
                        switch (status->code) {
                            case QR_EXPIRED:
                                qrState.stage = QrStage::Expired;
                                qrKey.clear();
                                break;
                            case QR_WAITING: qrState.stage = QrStage::Waiting; break;
                            case QR_SCANNED:
                                qrState.stage = QrStage::Scanned;
                                qrState.nickname = status->nickname;
                                qrState.avatar = status->avatar_url;
                                break;
                            case QR_CONFIRMED:
                                if (error.empty()) {
                                    succeed(profile, false, client);
                                } else {
                                    failure = error;
                                    qrState.stage = QrStage::Failed;
                                    qrKey.clear();
                                }
                                break;
                            default: break;
                        }
                    };
                },
                [serial](const std::string&) -> AsyncTasks::Continuation {
                    return [serial] {
                        if (serial == qrSerial) {
                            checking = false;
                        }
                    };
                });
    }

    void stop() {
        stopQr();
        smsClient.reset();
        working = false;
        smsSending = false;
    }
}
