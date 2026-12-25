// The media a page appended: for each SourceBuffer the init segment and the
// media segments (moof+mdat, ISO/IEC 14496-12) by presentation time.
// License: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

typedef std::shared_ptr<const std::string> Blob;

struct Segment {
	double start, end;
	Blob init, data;
};

struct Track {
	bool video = false;
	std::string pending; // the bytes of a box that is not complete yet
	std::string head;    // ftyp, waiting for its moov
	std::string moof;    // waiting for its mdat
	double start = 0, end = 0; // of the moof
	Blob init;
	uint32_t scale = 0, duration = 0; // of the time, of a sample (trex)
	uint32_t width = 0, height = 0;
	std::string pssh;
	std::vector<Segment> segments; // by start
};

struct Store {
	/* what the boxes can spare; WebKit allows itself 300 MB on a desk */
	static const size_t LIMIT = 48u << 20;

	std::mutex m; // of everything below, held by the callers
	std::condition_variable changed;
	std::map<int, Track> tracks;
	bool complete = false;   // endOfStream()
	int feed = 0;            // the running playback; its streams end with it
	double switchAt = -1;    // where the streams stopped for another init segment
	double position = 0;     // of the playback
	size_t bytes = 0;        // all segments

	bool full() const { return bytes >= LIMIT; }

	void append(Track &t, const std::string &data, double offset)
	{
		t.pending += data;
		size_t p = 0;
		while (p + 8 <= t.pending.size()) {
			uint64_t n = u32(t.pending, p);
			if (n == 1) {
				if (p + 16 > t.pending.size())
					break;
				n = u64(t.pending, p + 8);
			}
			if (n < 8 || n > t.pending.size() - p)
				break;
			box(t, t.pending.substr(p + 4, 4), t.pending.substr(p, (size_t)n), offset);
			p += (size_t)n;
		}
		t.pending.erase(0, p);
		if (bytes > LIMIT)
			evict();
		changed.notify_all();
	}

	/** the segments that begin in [from, to) */
	void remove(Track &t, double from, double to)
	{
		t.segments.erase(std::remove_if(t.segments.begin(), t.segments.end(),
						[&](const Segment &g) {
							bool gone = g.start >= from && g.start < to;
							if (gone)
								bytes -= g.data->size();
							return gone;
						}),
				 t.segments.end());
	}

	void drop(int id)
	{
		auto it = tracks.find(id);
		if (it == tracks.end())
			return;
		remove(it->second, -1e18, 1e18);
		tracks.erase(it);
		changed.notify_all();
	}

	void reset()
	{
		tracks.clear();
		bytes = 0;
		complete = false;
		position = 0;
		feed++;
		changed.notify_all();
	}

	std::vector<std::pair<double, double>> ranges(const Track &t) const
	{
		std::vector<std::pair<double, double>> r;
		for (const Segment &g : t.segments) {
			if (!r.empty() && g.start <= r.back().second + 0.12)
				r.back().second = std::max(r.back().second, g.end);
			else
				r.push_back({g.start, g.end});
		}
		return r;
	}

	double end() const
	{
		double e = 0;
		for (const auto &t : tracks)
			for (const Segment &g : t.second.segments)
				e = std::max(e, g.end);
		return e;
	}

	/** the segment to begin with at `time` */
	const Segment *at(const Track &t, double time) const
	{
		const Segment *found = nullptr;
		for (const Segment &g : t.segments)
			if (g.start <= time + 0.12 && g.end > time)
				found = &g;
		return found;
	}

	/** the one that follows the one from `start` to `end` */
	const Segment *after(const Track &t, double start, double end) const
	{
		for (const Segment &g : t.segments)
			if (g.start > start + 0.01 && g.end > end + 0.01 && g.start <= end + 0.5)
				return &g;
		return nullptr;
	}

private:
	/* what has been played, the oldest first (coded frame eviction) */
	void evict()
	{
		for (;;) {
			Track *oldest = nullptr;
			for (auto &t : tracks)
				if (!t.second.segments.empty() && t.second.segments[0].end < position - 5 &&
				    (!oldest || t.second.segments[0].start < oldest->segments[0].start))
					oldest = &t.second;
			if (!oldest || bytes <= LIMIT * 3 / 4)
				return;
			bytes -= oldest->segments[0].data->size();
			oldest->segments.erase(oldest->segments.begin());
		}
	}

	void box(Track &t, const std::string &type, const std::string &data, double offset)
	{
		if (type == "ftyp") {
			t.head = data;
		} else if (type == "moov") {
			std::string init = t.head + data;
			readMoov(t, init);
			if (!t.init || *t.init != init)
				t.init = std::make_shared<const std::string>(init);
		} else if (type == "moof") {
			t.moof = data;
			if (!readMoof(t, t.moof, offset))
				t.moof.clear();
		} else if (type == "mdat" && !t.moof.empty() && t.init) {
			Segment g{t.start, t.end, t.init, std::make_shared<const std::string>(t.moof + data)};
			t.moof.clear();
			// one of another quality takes the place of the old one
			remove(t, g.start - 0.02, std::max(g.start, g.end - 0.02));
			bytes += g.data->size();
			t.segments.insert(std::upper_bound(t.segments.begin(), t.segments.end(), g,
							   [](const Segment &a, const Segment &b) { return a.start < b.start; }),
					  g);
		}
	}

	/* ---- the boxes ---- */

	static uint32_t u32(const std::string &s, size_t p)
	{
		if (p + 4 > s.size())
			return 0;
		return (uint32_t)(uint8_t)s[p] << 24 | (uint32_t)(uint8_t)s[p + 1] << 16 | (uint32_t)(uint8_t)s[p + 2] << 8 | (uint8_t)s[p + 3];
	}
	static uint64_t u64(const std::string &s, size_t p) { return (uint64_t)u32(s, p) << 32 | u32(s, p + 4); }
	static void put32(std::string &s, size_t p, uint32_t v)
	{
		for (int i = 0; i < 4 && p + i < s.size(); i++)
			s[p + i] = (char)(v >> (24 - 8 * i));
	}

	/** of [from, to): f(type, begin of the box, begin of its content, its end) */
	template <class F> static void boxes(const std::string &s, size_t from, size_t to, F f)
	{
		while (from + 8 <= to) {
			uint64_t n = u32(s, from);
			size_t head = 8;
			if (n == 1) {
				n = u64(s, from + 8);
				head = 16;
			}
			if (n == 0)
				n = to - from;
			if (n < head || n > to - from)
				return;
			f(s.substr(from + 4, 4), from, from + head, from + (size_t)n);
			from += (size_t)n;
		}
	}
	template <class F> static void boxes(const std::string &s, const char *type, size_t from, size_t to, F f)
	{
		boxes(s, from, to, [&](const std::string &t, size_t, size_t b, size_t e) {
			if (t == type)
				f(b, e);
		});
	}

	static void readMoov(Track &t, const std::string &s)
	{
		t.pssh.clear();
		boxes(s, "moov", 0, s.size(), [&](size_t b, size_t e) {
			boxes(s, b, e, [&](const std::string &type, size_t begin, size_t, size_t end) {
				if (type == "pssh")
					t.pssh += s.substr(begin, end - begin);
			});
			boxes(s, "mvex", b, e, [&](size_t b, size_t e) {
				boxes(s, "trex", b, e, [&](size_t b, size_t) { t.duration = u32(s, b + 12); });
			});
			boxes(s, "trak", b, e, [&](size_t b, size_t e) {
				boxes(s, "tkhd", b, e, [&](size_t b, size_t e) {
					if (e - b >= 8) {
						t.width = u32(s, e - 8) >> 16;
						t.height = u32(s, e - 4) >> 16;
					}
				});
				boxes(s, "mdia", b, e, [&](size_t b, size_t e) {
					boxes(s, "mdhd", b, e, [&](size_t b, size_t e) {
						if (e > b)
							t.scale = u32(s, b + (s[b] ? 20 : 12));
					});
					boxes(s, "hdlr", b, e, [&](size_t b, size_t e) {
						if (e >= b + 12)
							t.video = s.compare(b + 8, 4, "vide") == 0;
					});
				});
			});
		});
	}

	/** the times of a fragment; its decode time is moved by `offset` seconds */
	static bool readMoof(Track &t, std::string &s, double offset)
	{
		bool ok = false;
		boxes(s, "moof", 0, s.size(), [&](size_t b, size_t e) {
			boxes(s, "traf", b, e, [&](size_t b, size_t e) {
				uint32_t standard = t.duration;
				int64_t time = 0;
				double low = 1e18, high = -1e18;
				boxes(s, "tfhd", b, e, [&](size_t b, size_t) {
					uint32_t flags = u32(s, b);
					if (flags & 8)
						standard = u32(s, b + 8 + (flags & 1 ? 8 : 0) + (flags & 2 ? 4 : 0));
				});
				boxes(s, "tfdt", b, e, [&](size_t b, size_t e) {
					bool large = e > b && s[b];
					time = large ? (int64_t)u64(s, b + 4) : u32(s, b + 4);
					if (offset == 0)
						return;
					time = std::max<int64_t>(0, time + (int64_t)(offset * t.scale + (offset < 0 ? -0.5 : 0.5)));
					if (large) {
						put32(s, b + 4, (uint32_t)(time >> 32));
						put32(s, b + 8, (uint32_t)time);
					} else {
						put32(s, b + 4, (uint32_t)time);
					}
				});
				boxes(s, "trun", b, e, [&](size_t b, size_t e) {
					uint32_t flags = u32(s, b), n = u32(s, b + 4);
					bool negative = e > b && s[b];
					size_t p = b + 8 + (flags & 1 ? 4 : 0) + (flags & 4 ? 4 : 0);
					for (uint32_t i = 0; i < n && p <= e; i++) {
						uint32_t d = standard;
						int64_t shift = 0;
						if (flags & 0x100) {
							d = u32(s, p);
							p += 4;
						}
						p += (flags & 0x200 ? 4 : 0) + (flags & 0x400 ? 4 : 0);
						if (flags & 0x800) {
							shift = negative ? (int32_t)u32(s, p) : (int64_t)u32(s, p);
							p += 4;
						}
						low = std::min(low, (double)(time + shift));
						high = std::max(high, (double)(time + shift + d));
						time += d;
					}
				});
				if (high > low && t.scale) {
					t.start = low / t.scale;
					t.end = high / t.scale;
					ok = true;
				}
			});
		});
		return ok;
	}
};
