/* The page's CDM (cdm.h), after libeplayer3's container_drm_cdm.cpp, whose
 * place it takes in the link; that one credits common/widevine/widevine.cpp
 * of https://github.com/MarkusVolk/libstb-hal, Copyright (C) 2026 Markus Volk.
 *
 * License: GPL-2.0-or-later
 */
#include "cdm.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <dlfcn.h>
#include <map>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/base64.h>
#include <libavutil/encryption_info.h>
#include "debug.h"
}
#include "cdm/content_decryption_module.h"
#include "container_drm_cdm.h"

#define cdm_info(fmt, x...) hal_info("[cdm] " fmt, ##x)

typedef std::vector<uint8_t> Bytes;
typedef std::chrono::steady_clock Clock;

static const char KEY_SYSTEM[] = "com.widevine.alpha";
typedef void *(*CreateCdm)(int, const char *, uint32_t, GetCdmHostFunc, void *);

static std::string libraryPath()
{
	/* where libeplayer3 looks for it too */
	const char *dir = getenv("LIBEPLAYER3_WIDEVINE_DIR");
	return std::string(dir && *dir ? dir : "/var/tuxbox/config/widevine") + "/libwidevinecdm.so";
}

/* loaded on first use and never unloaded: the CDM keeps state of its own */
static CreateCdm library()
{
	static std::mutex lock;
	static CreateCdm create = nullptr;
	std::lock_guard<std::mutex> l(lock);
	if (create)
		return create;

	std::string path = libraryPath();
	void *handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
	if (!handle) {
		const char *e = dlerror();
		cdm_info("%s\n", e ? e : "the CDM cannot be loaded");
		return nullptr;
	}
	auto init = (void (*)())dlsym(handle, "InitializeCdmModule_4");
	auto version = (const char *(*)())dlsym(handle, "GetCdmVersion");
	auto c = (CreateCdm)dlsym(handle, "CreateCdmInstance");
	if (!init || !version || !c) {
		cdm_info("%s is not a CDM of module version 4\n", path.c_str());
		dlclose(handle);
		return nullptr;
	}
	init();
	create = c;
	cdm_info("CDM %s from %s\n", version(), path.c_str());
	return create;
}

/* ---- what the CDM hands around -------------------------------------------- */

class Buffer : public cdm::Buffer
{
	Bytes data;
	uint32_t size = 0;

public:
	explicit Buffer(uint32_t capacity) : data(capacity) {}
	void Destroy() override { delete this; }
	uint32_t Capacity() const override { return data.size(); }
	uint8_t *Data() override { return data.data(); }
	void SetSize(uint32_t s) override { size = s; }
	uint32_t Size() const override { return size; }
};

class Block : public cdm::DecryptedBlock
{
	cdm::Buffer *buffer = nullptr;
	int64_t timestamp = 0;

public:
	~Block()
	{
		if (buffer)
			buffer->Destroy();
	}
	void SetDecryptedBuffer(cdm::Buffer *b) override { buffer = b; }
	cdm::Buffer *DecryptedBuffer() override { return buffer; }
	void SetTimestamp(int64_t t) override { timestamp = t; }
	int64_t Timestamp() const override { return timestamp; }
};

static std::string storeFolder;

/* what the CDM stores (persistentState): files in a folder of its own */
class File : public cdm::FileIO
{
	typedef cdm::FileIOClient::Status Status;
	std::recursive_mutex &cdmLock;
	cdm::FileIOClient *client;
	std::string path;
	std::shared_ptr<bool> open = std::make_shared<bool>(true);

	/* the answers come later, not from within the call */
	template <class F> void later(F f)
	{
		std::shared_ptr<bool> o = open;
		std::recursive_mutex *m = &cdmLock;
		std::thread([o, m, f] {
			std::lock_guard<std::recursive_mutex> l(*m);
			if (*o)
				f();
		}).detach();
	}

public:
	File(std::recursive_mutex &m, cdm::FileIOClient *c) : cdmLock(m), client(c) {}
	void Open(const char *n, uint32_t size) override
	{
		std::string name(n, size);
		bool ok = size > 0 && size <= 200 && name[0] != '_' && name[0] != '.' &&
			  name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::string::npos;
		if (ok)
			path = storeFolder + "/" + name;
		cdm::FileIOClient *c = client;
		later([c, ok] { c->OnOpenComplete(ok ? Status::kSuccess : Status::kError); });
	}
	void Read() override
	{
		std::string data;
		FILE *f = path.empty() ? nullptr : fopen(path.c_str(), "r");
		if (f) {
			char b[4096];
			size_t n;
			while ((n = fread(b, 1, sizeof(b), f)) > 0)
				data.append(b, n);
			fclose(f);
		}
		cdm::FileIOClient *c = client;
		later([c, data] { c->OnReadComplete(Status::kSuccess, (const uint8_t *)data.data(), data.size()); });
	}
	void Write(const uint8_t *data, uint32_t size) override
	{
		bool ok = false;
		std::string fresh = path + ".new";
		FILE *f = path.empty() ? nullptr : fopen(fresh.c_str(), "w");
		if (f) {
			ok = !size || fwrite(data, 1, size, f) == size;
			ok = !fclose(f) && ok && !rename(fresh.c_str(), path.c_str());
		}
		cdm::FileIOClient *c = client;
		later([c, ok] { c->OnWriteComplete(ok ? Status::kSuccess : Status::kError); });
	}
	void Close() override
	{
		*open = false;
		delete this;
	}
};

/* ---- a CDM and its host ------------------------------------------------------ */

static std::mutex eventsLock;
static std::condition_variable eventsCond;
static std::deque<std::pair<size_t, std::string>> events; /* the CDM's number, the event */
static std::atomic<bool> aborted{false};
static std::atomic<double> streamBase{0};

static std::string quoted(const std::string &s)
{
	return "\"" + s + "\""; /* base64, numbers, the CDM's session ids */
}

/* the name is the one of container_drm_cdm.h */
struct ContainerDrmCdm_s : public cdm::Host_10
{
	size_t number = 0;
	bool persists = false;
	cdm::ContentDecryptionModule_10 *cdm = nullptr;
	std::recursive_mutex cdmLock; /* one call into the CDM at a time */

	std::mutex creating; /* one new session at a time */
	std::mutex lock;     /* of what follows */
	std::condition_variable cond;
	std::map<uint32_t, std::string> done; /* promise -> "" or the error */
	std::string newSession;
	uint32_t promise = 0, keyChanges = 0, failures = 0;

	std::mutex timerLock;
	std::condition_variable timerCond;
	std::multimap<Clock::time_point, void *> timers;

	static void *host(int version, void *self)
	{
		return version == cdm::Host_10::kVersion ? static_cast<cdm::Host_10 *>((ContainerDrmCdm_s *)self) : nullptr;
	}

	bool ready()
	{
		std::lock_guard<std::recursive_mutex> l(cdmLock);
		if (cdm)
			return true;
		CreateCdm create = library();
		if (create)
			cdm = (cdm::ContentDecryptionModule_10 *)create(cdm::ContentDecryptionModule_10::kVersion, KEY_SYSTEM,
									 strlen(KEY_SYSTEM), host, this);
		if (!cdm)
			return false;
		std::thread(&ContainerDrmCdm_s::runTimers, this).detach();
		cdm->Initialize(false, persists, false);
		return true;
	}

	void runTimers()
	{
		std::unique_lock<std::mutex> l(timerLock);
		for (;;) {
			if (timers.empty()) {
				timerCond.wait(l);
				continue;
			}
			Clock::time_point due = timers.begin()->first;
			if (due > Clock::now()) {
				timerCond.wait_until(l, due);
				continue;
			}
			void *context = timers.begin()->second;
			timers.erase(timers.begin());
			l.unlock();
			{
				std::lock_guard<std::recursive_mutex> c(cdmLock);
				cdm->TimerExpired(context);
			}
			l.lock();
		}
	}

	/* "" once the promise is kept, else why not */
	std::string wait(uint32_t id)
	{
		std::unique_lock<std::mutex> l(lock);
		if (!cond.wait_for(l, std::chrono::seconds(4), [&] { return done.count(id) > 0; }))
			return "no answer of the CDM";
		std::string r = done[id];
		done.erase(id);
		return r;
	}
	void settle(uint32_t id, const std::string &result)
	{
		std::lock_guard<std::mutex> l(lock);
		done[id] = result;
		cond.notify_all();
	}
	void event(const char *type, const char *session, uint32_t size, const std::string &more)
	{
		std::lock_guard<std::mutex> l(eventsLock);
		events.push_back({number, "{\"t\":" + quoted(type) + ",\"s\":" + quoted(std::string(session, size)) + more + "}"});
		eventsCond.notify_all();
	}

	/* cdm::Host_10 */
	cdm::Buffer *Allocate(uint32_t capacity) override { return new Buffer(capacity); }
	void SetTimer(int64_t ms, void *context) override
	{
		std::lock_guard<std::mutex> l(timerLock);
		timers.insert({Clock::now() + std::chrono::milliseconds(ms), context});
		timerCond.notify_all();
	}
	cdm::Time GetCurrentWallTime() override
	{
		struct timespec t;
		clock_gettime(CLOCK_REALTIME, &t);
		return t.tv_sec + t.tv_nsec / 1e9;
	}
	void OnInitialized(bool ok) override
	{
		if (!ok)
			cdm_info("the CDM did not initialise\n");
	}
	void OnResolveKeyStatusPromise(uint32_t id, cdm::KeyStatus) override { settle(id, ""); }
	void OnResolveNewSessionPromise(uint32_t id, const char *session, uint32_t size) override
	{
		{
			std::lock_guard<std::mutex> l(lock);
			newSession.assign(session, size);
		}
		settle(id, "");
	}
	void OnResolvePromise(uint32_t id) override { settle(id, ""); }
	void OnRejectPromise(uint32_t id, cdm::Exception e, uint32_t code, const char *message, uint32_t size) override
	{
		cdm_info("the CDM refuses (%u/%u): %.*s\n", (unsigned)e, (unsigned)code, (int)size, message);
		settle(id, "refused " + std::to_string((unsigned)e) + "/" + std::to_string(code));
	}
	void OnSessionMessage(const char *session, uint32_t n, cdm::MessageType type, const char *message, uint32_t size) override
	{
		event("message", session, n,
		      ",\"mt\":" + std::to_string((int)type) + ",\"d\":" + quoted(cdmhost::base64(std::string(message, size))));
	}
	void OnSessionKeysChange(const char *session, uint32_t n, bool, const cdm::KeyInformation *k, uint32_t count) override
	{
		std::string list;
		for (uint32_t i = 0; i < count; i++) {
			list += std::string(i ? "," : "") + "[" + quoted(cdmhost::base64(std::string((const char *)k[i].key_id, k[i].key_id_size))) +
				"," + std::to_string((int)k[i].status) + "]";
			cdm_info("key %u of %u: status %d\n", i + 1, count, (int)k[i].status);
		}
		{
			std::lock_guard<std::mutex> l(lock);
			keyChanges++;
			cond.notify_all();
		}
		event("keys", session, n, ",\"k\":[" + list + "]");
	}
	void OnExpirationChange(const char *session, uint32_t n, cdm::Time t) override
	{
		event("expiration", session, n, ",\"at\":" + std::to_string(t));
	}
	void OnSessionClosed(const char *session, uint32_t n) override { event("closed", session, n, ""); }
	void SendPlatformChallenge(const char *, uint32_t, const char *, uint32_t) override
	{
		cdm::PlatformChallengeResponse none = {};
		cdm->OnPlatformChallengeResponse(none);
	}
	void EnableOutputProtection(uint32_t) override {}
	/* HDMI, HDCP is not known to be on */
	void QueryOutputProtectionStatus() override
	{
		cdm->OnQueryOutputProtectionStatus(cdm::kQuerySucceeded, cdm::kLinkTypeHDMI, cdm::kProtectionNone);
	}
	void OnDeferredInitializationDone(cdm::StreamType, cdm::Status) override {}
	cdm::FileIO *CreateFileIO(cdm::FileIOClient *client) override { return persists ? new File(cdmLock, client) : nullptr; }
	void RequestStorageId(uint32_t version) override { cdm->OnStorageId(version, nullptr, 0); }
};

/* ---- the CDMs: one for each MediaKeys of the page ------------------------------ */

static std::mutex allLock;
static std::vector<ContainerDrmCdm_s *> all;
static ContainerDrmCdm_s *current;                          /* the media element's */
static std::map<std::string, ContainerDrmCdm_s *> sessions; /* whose they are */

static ContainerDrmCdm_s *numbered(const std::string &n)
{
	std::lock_guard<std::mutex> l(allLock);
	size_t number = strtoul(n.c_str(), nullptr, 10);
	for (ContainerDrmCdm_s *c : all)
		if (number && c->number == number)
			return c;
	return nullptr;
}

static ContainerDrmCdm_s *owner(const std::string &session)
{
	std::lock_guard<std::mutex> l(allLock);
	auto it = sessions.find(session);
	return it == sessions.end() ? nullptr : it->second;
}

static ContainerDrmCdm_s *playing()
{
	std::lock_guard<std::mutex> l(allLock);
	return current;
}

namespace cdmhost {

bool present()
{
	return access(libraryPath().c_str(), R_OK) == 0;
}

void store(const std::string &folder)
{
	storeFolder = folder;
}

std::string base64(const std::string &s)
{
	std::string out(AV_BASE64_SIZE(s.size()), 0);
	av_base64_encode(&out[0], out.size(), (const uint8_t *)s.data(), s.size());
	out.resize(strlen(out.c_str()));
	return out;
}

std::string unbase64(const std::string &s)
{
	std::string out(s.size() + 4, 0);
	int n = av_base64_decode((uint8_t *)&out[0], s.c_str(), out.size());
	out.resize(n > 0 ? n : 0);
	return out;
}

static std::string answer(const std::string &error)
{
	return error.empty() ? "{\"ok\":1}" : "{\"err\":" + quoted(error) + "}";
}

/* f makes the call with the number of a new promise; "" once it is kept */
template <class F> static std::string ask(ContainerDrmCdm_s *c, F f)
{
	if (!c || !c->ready())
		return "no such CDM";
	uint32_t id;
	{
		std::lock_guard<std::recursive_mutex> l(c->cdmLock);
		id = ++c->promise;
		f(c->cdm, id);
	}
	return c->wait(id);
}

std::string open(bool persistentState)
{
	if (persistentState && (storeFolder.empty() || (mkdir(storeFolder.c_str(), 0700) != 0 && errno != EEXIST)))
		return answer("nothing can be stored");
	std::unique_ptr<ContainerDrmCdm_s> c(new ContainerDrmCdm_s);
	c->persists = persistentState;
	std::lock_guard<std::mutex> l(allLock);
	/* a number no page before this process has */
	c->number = getpid() * 100ul + all.size() + 1;
	if (!c->ready()) {
		return answer("the CDM cannot be loaded");
	}
	all.push_back(c.get());
	if (!current)
		current = c.get();
	return "{\"id\":" + std::to_string(c.release()->number) + "}";
}

std::string use(const std::string &n)
{
	ContainerDrmCdm_s *c = numbered(n);
	if (!c)
		return answer("no such CDM");
	std::lock_guard<std::mutex> l(allLock);
	current = c;
	return answer("");
}

std::string certificate(const std::string &n, const std::string &data)
{
	return answer(ask(numbered(n), [&](cdm::ContentDecryptionModule_10 *cdm, uint32_t id) {
		cdm->SetServerCertificate(id, (const uint8_t *)data.data(), data.size());
	}));
}

std::string create(const std::string &n, const std::string &type, const std::string &data)
{
	ContainerDrmCdm_s *c = numbered(n);
	if (!c)
		return answer("no such CDM");
	std::lock_guard<std::mutex> one(c->creating);
	std::string error = ask(c, [&](cdm::ContentDecryptionModule_10 *cdm, uint32_t id) {
		cdm->CreateSessionAndGenerateRequest(id, cdm::kTemporary, type == "keyids" ? cdm::kKeyIds : cdm::kCenc,
						     (const uint8_t *)data.data(), data.size());
	});
	if (!error.empty())
		return answer(error);
	std::string session;
	{
		std::lock_guard<std::mutex> l(c->lock);
		session = c->newSession;
	}
	std::lock_guard<std::mutex> l(allLock);
	sessions[session] = c;
	return "{\"id\":" + quoted(session) + "}";
}

std::string update(const std::string &session, const std::string &response)
{
	return answer(ask(owner(session), [&](cdm::ContentDecryptionModule_10 *cdm, uint32_t id) {
		cdm->UpdateSession(id, session.data(), session.size(), (const uint8_t *)response.data(), response.size());
	}));
}

std::string close(const std::string &session)
{
	std::string r = answer(ask(owner(session), [&](cdm::ContentDecryptionModule_10 *cdm, uint32_t id) {
		cdm->CloseSession(id, session.data(), session.size());
	}));
	std::lock_guard<std::mutex> l(allLock);
	sessions.erase(session);
	return r;
}

/* only of the CDMs asked for: a page that is just leaving must not take the
 * events of the next one */
std::string poll(const std::string &cdms, int ms)
{
	std::string numbers = " " + cdms + " ", out = "[";
	auto wanted = [&](const std::pair<size_t, std::string> &e) {
		return numbers.find(" " + std::to_string(e.first) + " ") != std::string::npos;
	};
	std::unique_lock<std::mutex> l(eventsLock);
	eventsCond.wait_for(l, std::chrono::milliseconds(ms), [&] { return std::any_of(events.begin(), events.end(), wanted); });
	for (auto e = events.begin(); e != events.end();) {
		if (wanted(*e)) {
			out += (out.size() > 1 ? "," : "") + e->second;
			e = events.erase(e);
		} else {
			++e;
		}
	}
	return out + "]";
}

void base(double seconds)
{
	streamBase = seconds;
}

void abort(bool on)
{
	aborted = on;
}

} // namespace cdmhost

/* ---- libeplayer3's side: container_drm_cdm.h ------------------------------------- */

int32_t container_drm_cdm_present(void)
{
	return 1;
}

/* for every input, encrypted or not */
int32_t container_drm_cdm_open(ContainerDrmCdm_t **cdm, AVFormatContext *ctx, const char *, const char *, int32_t (*)(void *), void *)
{
	/* the inputs begin with segments of different times: all count from one,
	 * or audio and video would be moved against each other */
	ctx->start_time = (int64_t)(streamBase * AV_TIME_BASE);
	/* a handle only: the page may change the CDM while it plays */
	static ContainerDrmCdm_s none;
	*cdm = &none;
	return 1;
}

void container_drm_cdm_close(ContainerDrmCdm_t *)
{
}

/* decrypts; waits up to ten seconds for a key, the page may still be
 * fetching the license */
static cdm::Status decrypt(ContainerDrmCdm_s *&c, const cdm::InputBuffer_2 &in, Block &out)
{
	for (int tries = 0;; tries++) {
		uint32_t known = 0;
		if (c) {
			{
				std::lock_guard<std::mutex> l(c->lock);
				known = c->keyChanges;
			}
			std::lock_guard<std::recursive_mutex> l(c->cdmLock);
			cdm::Status status = c->cdm->Decrypt(in, &out);
			if (status != cdm::kNoKey)
				return status;
		}
		if (tries == 100 || aborted)
			return cdm::kNoKey;
		if (c) {
			std::unique_lock<std::mutex> l(c->lock);
			c->cond.wait_for(l, std::chrono::milliseconds(100), [&] { return c->keyChanges != known; });
		} else {
			usleep(100 * 1000);
		}
		c = playing();
	}
}

int32_t container_drm_cdm_decrypt(ContainerDrmCdm_t *, AVPacket *pkt)
{
	size_t size = 0;
	uint8_t *side = av_packet_get_side_data(pkt, AV_PKT_DATA_ENCRYPTION_INFO, &size);
	if (!side)
		return 0;
	AVEncryptionInfo *info = av_encryption_info_get_side_data(side, size);
	if (!info)
		return -1;

	/* the encrypted parts of the sample: offset, size; all of it without subsamples */
	std::vector<std::pair<uint32_t, uint32_t>> parts;
	uint64_t end = 0;
	for (uint32_t i = 0; i < info->subsample_count; i++) {
		end += info->subsamples[i].bytes_of_clear_data;
		if (info->subsamples[i].bytes_of_protected_data)
			parts.push_back({(uint32_t)end, info->subsamples[i].bytes_of_protected_data});
		end += info->subsamples[i].bytes_of_protected_data;
	}
	if (!info->subsample_count) {
		parts.push_back({0u, (uint32_t)pkt->size});
		end = pkt->size;
	}

	bool cbcs = info->scheme == MKBETAG('c', 'b', 'c', 's');
	cdm::Status status = cdm::kSuccess;
	bool ok = end <= (uint64_t)pkt->size && info->iv_size <= 16 && (cbcs || info->scheme == MKBETAG('c', 'e', 'n', 'c')) &&
		  av_packet_make_writable(pkt) >= 0;
	uint8_t iv[16] = {0};
	if (ok)
		memcpy(iv, info->iv, info->iv_size);

	/* the CDM decrypts only a single subsample without clear bytes: the parts
	 * of a cenc sample go to it as one block, those of a cbcs sample one by
	 * one, as inputstream.adaptive does it */
	ContainerDrmCdm_s *c = playing();
	Bytes block;
	for (size_t first = 0; ok && first < parts.size();) {
		size_t last = cbcs ? first + 1 : parts.size();
		block.clear();
		for (size_t i = first; i < last; i++)
			block.insert(block.end(), pkt->data + parts[i].first, pkt->data + parts[i].first + parts[i].second);

		cdm::SubsampleEntry whole = {0, (uint32_t)block.size()};
		cdm::InputBuffer_2 in = {};
		in.data = block.data();
		in.data_size = block.size();
		in.encryption_scheme = cbcs ? cdm::EncryptionScheme::kCbcs : cdm::EncryptionScheme::kCenc;
		in.key_id = info->key_id;
		in.key_id_size = info->key_id_size;
		in.iv = iv;
		in.iv_size = sizeof(iv);
		in.subsamples = &whole;
		in.num_subsamples = 1;
		in.pattern = {info->crypt_byte_block, info->skip_byte_block};
		in.timestamp = pkt->pts;

		Block out;
		status = decrypt(c, in, out);
		cdm::Buffer *b = out.DecryptedBuffer();
		ok = status == cdm::kSuccess && b && b->Size() == block.size();
		if (!ok)
			break;
		const uint8_t *clear = b->Data();
		for (size_t i = first; i < last; i++) {
			memcpy(pkt->data + parts[i].first, clear, parts[i].second);
			clear += parts[i].second;
		}
		first = last;
	}
	av_encryption_info_free(info);

	if (!ok) {
		/* a track without a license fails with every packet */
		if (!c || c->failures++ < 5)
			cdm_info("a packet of stream %d does not decrypt, status %u%s\n", pkt->stream_index, (unsigned)status,
				 status == cdm::kNoKey ? " (no key)" : "");
		return -1;
	}
	av_packet_side_data_remove(pkt->side_data, &pkt->side_data_elems, AV_PKT_DATA_ENCRYPTION_INFO);
	return 0;
}
