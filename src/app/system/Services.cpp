#include "app/system/Services.h"
#include "app/music/Account.h"
#include "app/music/Downloads.h"
#include "app/music/LocalIndex.h"
#include "app/music/LocalMusic.h"
#include "app/music/Login.h"
#include "app/music/Lyrics.h"
#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"
#include "app/music/Recognizer.h"
#include "app/player/MvPlayer.h"
#include "app/player/Player.h"
#include "app/system/ProxyHttp.h"

namespace Services {

    void start() {
        ProxyHttp::start();
        MusicApi::start();
        Account::start();
        Player::start();
        Downloads::start();
        LocalIndex::start();
        LocalMusic::start();
    }

    void poll() {
        MusicApi::poll();
        Login::poll();
        MusicSearch::poll();
        Player::poll();
        Lyrics::poll();
        MvPlayer::poll();
        Downloads::poll();
        LocalIndex::poll();
        LocalMusic::poll();
        Recognizer::poll();
    }

    void stop() {
        Recognizer::stop();
        LocalMusic::stop();
        LocalIndex::stop();
        Downloads::stop();
        MvPlayer::close();
        Player::stop();
        Login::stop();
        Account::stop();
        MusicApi::stop();
    }
}
