// The CDM behind the page's Encrypted Media Extensions: the page makes the
// sessions and carries the messages to its license server itself; libeplayer3
// has its packets decrypted here instead of by its own CDM client. The
// decrypted packets go to the decoder and nowhere else.
// License: GPL-2.0-or-later
#pragma once
#include <string>

namespace cdmhost {
/** where the CDM is on the box; false: the pages get no key system */
bool present();
/** for persistentState: a folder for what the CDM stores, "" for none */
void store(const std::string &folder);

/* The requests of js/web_mse.js, answered in JSON: {"id":...} or {"ok":1},
 * else {"err":"why"}. Data (certificates, messages) in bytes, not base64. */
std::string open(bool persistentState);
/** the media element uses this one from now on (setMediaKeys) */
std::string use(const std::string &cdm);
std::string certificate(const std::string &cdm, const std::string &data);
std::string create(const std::string &cdm, const std::string &initDataType, const std::string &initData);
std::string update(const std::string &session, const std::string &response);
std::string close(const std::string &session);
/** the next events of these CDMs ("N N ..."), waited for up to `ms` */
std::string poll(const std::string &cdms, int ms);

/** the stream time all inputs of the player count from, in seconds */
void base(double seconds);
/** ends a decryption that still waits for its key */
void abort(bool on);

std::string base64(const std::string &);
std::string unbase64(const std::string &);
} // namespace cdmhost
