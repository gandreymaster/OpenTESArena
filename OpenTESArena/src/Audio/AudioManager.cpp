#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

#include "al.h"
#include "alc.h"
#include "SDL_audio.h"

#include "alext.h" // Using local copy (+ "efx.h") to guarantee existence on system.
#include "AudioManager.h"
#include "MusicDefinition.h"
#include "WildMidi.h"
#include "../Assets/VOCFile.h"
#include "../Game/Options.h"
#include "../Math/Constants.h"
#include "../Math/Matrix4.h"
#include "../Math/Vector3.h"
#include "../Math/Vector4.h"
#include "../Utilities/Platform.h"

#include "components/debug/Debug.h"
#include "components/utilities/Span.h"
#include "components/utilities/String.h"
#include "components/utilities/TextLinesFile.h"
#include "components/vfs/manager.hpp"

namespace
{
	constexpr ALuint INVALID_SOURCE = 0;
	constexpr ALfloat DEFAULT_3D_REFERENCE_DISTANCE = 3.5f;
	constexpr ALfloat DEFAULT_3D_ROLLOFF_FACTOR = 0.6f;

	std::string NormalizeSoundKey(const std::string &path)
	{
		std::string normalized;
		normalized.reserve(path.size());
		for (const char c : path)
		{
			if (c == '\\')
			{
				normalized.push_back('/');
			}
			else
			{
				normalized.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
			}
		}
		return normalized;
	}

	ALint GetDefaultAudioResampler()
	{
		return alGetInteger(AL_DEFAULT_RESAMPLER_SOFT);
	}

	ALint GetAudioResamplingIndex(int resamplingOption)
	{
		const ALint resamplerCount = alGetInteger(AL_NUM_RESAMPLERS_SOFT);
		const ALint defaultResampler = GetDefaultAudioResampler();

		if (resamplingOption == 0)
		{
			return defaultResampler;
		}
		else if (resamplingOption == 1)
		{
			// Fastest.
			return 0;
		}
		else if (resamplingOption == 2)
		{
			// Medium.
			return std::min(defaultResampler + 1, resamplerCount - 1);
		}
		else if (resamplingOption == 3)
		{
			// Best.
			return resamplerCount - 1;
		}
		else
		{
			DebugUnhandledReturnMsg(ALint, std::to_string(resamplingOption));
		}
	}

	bool ProcessVocRepairLine(const std::string_view text, std::string *outFilename, VocRepairSpan *outSpan)
	{
		constexpr int expectedTokenCount = 4;
		std::string_view tokens[expectedTokenCount];
		if (!StringView::splitExpected<expectedTokenCount>(text, ',', tokens))
		{
			DebugLogErrorFormat("Invalid .VOC repair format, skipping: \"%s\"", text);
			return false;
		}

		*outFilename = tokens[0];

		const std::string_view startIndexView = tokens[1];
		std::from_chars_result result = std::from_chars(startIndexView.data(), startIndexView.data() + startIndexView.size(), outSpan->startIndex);
		if (result.ec != std::errc())
		{
			DebugLogError("Couldn't parse .VOC repair startIndex \"" + std::string(startIndexView) + "\".");
			return false;
		}

		const std::string_view countView = tokens[2];
		result = std::from_chars(countView.data(), countView.data() + countView.size(), outSpan->count);
		if (result.ec != std::errc())
		{
			DebugLogError("Couldn't parse .VOC repair count \"" + std::string(countView) + "\".");
			return false;
		}

		const std::string_view replacementByteView = tokens[3];
		result = std::from_chars(replacementByteView.data(), replacementByteView.data() + replacementByteView.size(), outSpan->replacementSample);
		if (result.ec != std::errc())
		{
			DebugLogError("Couldn't parse .VOC repair replacementByte \"" + std::string(replacementByteView) + "\".");
			return false;
		}

		return true;
	}
}

SoundInstance::SoundInstance()
{
	this->isOneShot = false;
	this->is3D = false;
	this->source = INVALID_SOURCE;
}

void SoundInstance::init(const std::string &filename, bool isOneShot, bool is3D)
{
	DebugAssert(this->source == INVALID_SOURCE);
	this->filename = filename;
	this->isOneShot = isOneShot;
	this->is3D = is3D;
}

std::unique_ptr<MidiDevice> MidiDevice::sInstance;

class OpenALStream
{
private:
	std::deque<ALuint> *mFreeSourcesPtr; // Free sources owned by audio manager.
	MidiSong *mSong;
	bool mLoop;

	/* Background thread and control. */
	std::atomic<bool> mQuit;
	std::thread mThread;

	/* Playback source and buffer queue. */
	static constexpr int sBufferFrames = 16384;
	ALuint mSource;
	std::array<ALuint, 4> mBuffers;
	ALuint mBufferIdx;

	/* Stream format. */
	ALenum mFormat;
	ALuint mSampleRate;
	ALuint mFrameSize;

	bool threadIsValid() const
	{
		return mThread.get_id() != std::thread::id();
	}

	/* Read samples from the song and fill the given OpenAL buffer ID (buffer
	 * vector is for temporary storage). Returns true if the buffer was filled.
	 */
	bool fillBuffer(ALuint bufid, Span<char> buffer)
	{
		size_t totalSize = 0;
		bool justRewound = false;
		while (totalSize < buffer.getCount())
		{
			const size_t framesToGet = (buffer.getCount() - totalSize) / mFrameSize;
			const size_t framesReceived = mSong->read(buffer.begin() + totalSize, framesToGet);

			if ((framesReceived == 0) && justRewound)
			{
				// Empty or unreadable looping song: avoid spinning forever.
				break;
			}
			justRewound = false;

			bool shouldBreak = false;
			if (framesReceived < framesToGet)
			{
				if (mLoop)
				{
					/* End of song, rewind to loop. */
					const size_t beginOffset = 0;
					const bool success = mSong->seek(beginOffset);
					if (!success)
					{
						break;
					}
					justRewound = (framesReceived == 0);
				}
				else
				{
					/* Don't receive more song data. */
					shouldBreak = true;
				}
			}

			totalSize += framesReceived * mFrameSize;

			if (shouldBreak)
			{
				break;
			}
		}

		if (totalSize == 0)
			return false;

		std::fill(buffer.begin() + totalSize, buffer.end(), 0);
		alBufferData(bufid, mFormat, buffer.begin(), static_cast<ALsizei>(buffer.getCount()), mSampleRate);
		return true;
	}

	/* Fill buffers to fill up the source queue. Returns the number of buffers
	 * queued.
	 */
	ALint fillBufferQueue(Span<char> buffer)
	{
		ALint queued;
		alGetSourcei(mSource, AL_BUFFERS_QUEUED, &queued);
		while (queued < mBuffers.size())
		{
			ALuint bufid = mBuffers[mBufferIdx];
			if (!fillBuffer(bufid, buffer))
				break;
			mBufferIdx = (mBufferIdx + 1) % mBuffers.size();
			alSourceQueueBuffers(mSource, 1, &bufid);
			queued++;
		}
		return queued;
	}

	/* A method run in a backround thread, to keep filling the queue with new
	 * audio over time.
	 */
	void backgroundProc()
	{
		Platform::setThreadName("Music");

		/* Temporary storage to read samples into, before passing to OpenAL.
		 * Kept here to avoid reallocating it during playback.
		 */
		Buffer<char> buffer(sBufferFrames * mFrameSize);

		while (!mQuit.load())
		{
			/* First, make sure the buffer queue is filled. */
			fillBufferQueue(buffer);

			ALint state;
			alGetSourcei(mSource, AL_SOURCE_STATE, &state);
			if (state != AL_PLAYING && state != AL_PAUSED)
			{
				/* If the source is not playing or paused, it either underrun
				 * or hasn't started at all yet. So remove any buffers that
				 * have been played (will be 0 when first starting).
				 */
				ALint processed;
				alGetSourcei(mSource, AL_BUFFERS_PROCESSED, &processed);
				while (processed > 0)
				{
					ALuint bufid;
					alSourceUnqueueBuffers(mSource, 1, &bufid);
					processed--;
				}

				/* Make sure the buffer queue is still filled, in case another
				 * buffer had finished before checking the state and after the
				 * last fill. If the queue is empty, playback is over.
				 */
				if (fillBufferQueue(buffer) == 0)
				{
					mQuit.store(true);
					return;
				}

				/* Now start the sound source. */
				alSourcePlay(mSource);
			}

			ALint processed;
			alGetSourcei(mSource, AL_BUFFERS_PROCESSED, &processed);
			if (processed == 0)
			{
				/* Wait until a buffer in the queue has been processed. */
				do {
					std::this_thread::sleep_for(std::chrono::milliseconds(50));
					if (mQuit.load()) break;
					alGetSourcei(mSource, AL_BUFFERS_PROCESSED, &processed);
				} while (processed == 0);
			}
			/* Remove processed buffers, then restart the loop to keep the
			 * queue filled.
			 */
			while (processed > 0)
			{
				ALuint bufid;
				alSourceUnqueueBuffers(mSource, 1, &bufid);
				processed--;
			}
		}
	}

public:
	OpenALStream(std::deque<ALuint> *freeSources, MidiSong *song)
		: mQuit(false)
	{
		mFreeSourcesPtr = freeSources;
		mSong = song;
		mSource = 0;
		mBuffers.fill(0);
		mBufferIdx = 0;
		mFormat = 0;
		mSampleRate = 0;
		mFrameSize = 0;
		mLoop = false;
	}

	~OpenALStream()
	{
		if (threadIsValid())
		{
			/* Tell the thread to quit and wait for it to stop. */
			mQuit.store(true);
			mThread.join();
		}
		if (mSource)
		{
			/* Stop the source, remove the buffers, then put it back so it can
			 * be used again.
			 */
			alSourceRewind(mSource);
			alSourcei(mSource, AL_BUFFER, 0);
			alSourcef(mSource, AL_ROLLOFF_FACTOR, DEFAULT_3D_ROLLOFF_FACTOR);
			alSourcef(mSource, AL_REFERENCE_DISTANCE, DEFAULT_3D_REFERENCE_DISTANCE);
			alSourcei(mSource, AL_SOURCE_RELATIVE, AL_FALSE);
			alSource3f(mSource, AL_POSITION, 0.0f, 0.0f, 0.0f);
			mFreeSourcesPtr->push_front(mSource);
		}
		/* Delete the buffers used for the queue. */
		alDeleteBuffers(static_cast<ALsizei>(mBuffers.size()), mBuffers.data());
	}

	bool isPlaying() const
	{
		return threadIsValid() && !mQuit.load();
	}

	void play()
	{
		/* If the source is already playing (thread exists and isn't stopped),
		 * don't do anything.
		 */
		if (threadIsValid())
		{
			if (!mQuit.load())
				return;
			mThread.join();
		}

		/* Reset the source and clear any buffers that may be on it. */
		alSourceRewind(mSource);
		alSourcei(mSource, AL_BUFFER, 0);
		mBufferIdx = 0;
		mQuit.store(false);

		/* Start the background thread processing. */
		mThread = std::thread(std::mem_fn(&OpenALStream::backgroundProc), this);
	}

	void stop()
	{
		if (threadIsValid())
		{
			mQuit.store(true);
			mThread.join();
		}

		alSourceRewind(mSource);
		alSourcei(mSource, AL_BUFFER, 0);
		mBufferIdx = 0;
	}

	void setVolume(float volume)
	{
		DebugAssert(mSource != 0);
		alSourcef(mSource, AL_GAIN, volume);
	}

	bool init(ALuint source, float volume, bool loop)
	{
		DebugAssert(mSource == 0);

		/* Clear existing errors */
		alGetError();

		alGenBuffers(static_cast<ALsizei>(mBuffers.size()), mBuffers.data());
		if (alGetError() != AL_NO_ERROR)
		{
			mBuffers.fill(0);
			return false;
		}

		/* Set the default properties for localized playback */
		alSource3f(source, AL_DIRECTION, 0.0f, 0.0f, 0.0f);
		alSource3f(source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
		alSource3f(source, AL_POSITION, 0.0f, 0.0f, 0.0f);
		alSourcef(source, AL_GAIN, volume);
		alSourcef(source, AL_PITCH, 1.0f);
		alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
		alSourcef(source, AL_SEC_OFFSET, 0.0f);
		alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
		alSourcei(source, AL_LOOPING, AL_FALSE);

		if (alGetError() != AL_NO_ERROR)
			return false;

		int srate;
		mSong->getFormat(&srate);

		/* Currently hard-coded to 16-bit stereo. */
		mFormat = AL_FORMAT_STEREO16;
		mFrameSize = 4;
		mSampleRate = srate;

		mSource = source;
		const bool loopHandledBySong = mSong->setLoop(loop);
		mLoop = loop && !loopHandledBySong;
		return true;
	}
};

// Built-in Windows General MIDI fallback player for Miles Sound System .XMI files when WildMIDI/eawpats is absent.
class WindowsMidiPlayer
{
private:
#ifdef _WIN32
	struct MidiEvent
	{
		uint32_t tick;
		uint8_t status;
		uint8_t data1;
		uint8_t data2;
		uint32_t order;
	};

	std::vector<MidiEvent> mEvents;
	uint32_t mTotalTicks = 0;
	bool mLoop = false;
	std::atomic<bool> mQuit{ true };
	std::atomic<bool> mPlaying{ false };
	std::atomic<float> mVolume{ 1.0f };
	std::mutex mMidiMutex;
	HMIDIOUT mMidiOut = nullptr;
	std::array<uint8_t, 16> mChannelVolumes{};
	std::thread mThread;

	static uint32_t ReadBE32(const uint8_t *p)
	{
		return (static_cast<uint32_t>(p[0]) << 24) |
			(static_cast<uint32_t>(p[1]) << 16) |
			(static_cast<uint32_t>(p[2]) << 8) |
			static_cast<uint32_t>(p[3]);
	}

	static uint32_t ReadVLQ(const uint8_t *data, size_t size, size_t *offset)
	{
		uint32_t val = 0;
		for (int i = 0; (i < 4) && (*offset < size); i++)
		{
			const uint8_t b = data[(*offset)++];
			val = (val << 7) | (b & 0x7Fu);
			if ((b & 0x80u) == 0)
			{
				break;
			}
		}
		return val;
	}

	bool parseXmi(const uint8_t *bytes, size_t size)
	{
		mEvents.clear();
		mTotalTicks = 0;

		// Locate first IFF "EVNT" chunk in the .XMI container.
		size_t evntStart = 0;
		size_t evntSize = 0;
		for (size_t i = 0; (i + 8) <= size; i++)
		{
			if ((bytes[i] == 'E') && (bytes[i + 1] == 'V') && (bytes[i + 2] == 'N') && (bytes[i + 3] == 'T'))
			{
				const uint32_t chunkLen = ReadBE32(bytes + i + 4);
				if ((i + 8 + chunkLen) <= size)
				{
					evntStart = i + 8;
					evntSize = chunkLen;
					break;
				}
			}
		}

		if (evntSize == 0)
		{
			return false;
		}

		const uint8_t *ev = bytes + evntStart;
		size_t pos = 0;
		uint32_t curTick = 0;
		uint32_t order = 0;

		while (pos < evntSize)
		{
			const uint8_t b = ev[pos];
			if (b < 0x80u)
			{
				curTick += b;
				pos++;
				continue;
			}

			pos++;
			if (b == 0xFFu)
			{
				if (pos >= evntSize) break;
				const uint8_t metaType = ev[pos++];
				const uint32_t metaLen = ReadVLQ(ev, evntSize, &pos);
				if (metaType == 0x2Fu) // End of Track
				{
					break;
				}
				pos = std::min(pos + metaLen, evntSize);
				continue;
			}

			if ((b == 0xF0u) || (b == 0xF7u))
			{
				const uint32_t sysLen = ReadVLQ(ev, evntSize, &pos);
				pos = std::min(pos + sysLen, evntSize);
				continue;
			}

			const uint8_t high = b & 0xF0u;
			const uint8_t ch = b & 0x0Fu;
			if (high == 0x90u)
			{
				if ((pos + 2) > evntSize) break;
				const uint8_t note = ev[pos++];
				const uint8_t vel = ev[pos++];
				const uint32_t dur = ReadVLQ(ev, evntSize, &pos);
				mEvents.push_back({ curTick, b, note, vel, order++ });
				mEvents.push_back({ curTick + dur, static_cast<uint8_t>(0x80u | ch), note, 0, order++ });
			}
			else if ((high == 0xC0u) || (high == 0xD0u))
			{
				if (pos >= evntSize) break;
				const uint8_t d1 = ev[pos++];
				mEvents.push_back({ curTick, b, d1, 0, order++ });
			}
			else if ((high == 0x80u) || (high == 0xA0u) || (high == 0xB0u) || (high == 0xE0u))
			{
				if ((pos + 2) > evntSize) break;
				const uint8_t d1 = ev[pos++];
				const uint8_t d2 = ev[pos++];
				// Skip Miles AIL internal loop/bank controllers (CC 110..119) on GM synth.
				if ((high == 0xB0u) && (d1 >= 110u) && (d1 <= 119u))
				{
					continue;
				}
				mEvents.push_back({ curTick, b, d1, d2, order++ });
			}
		}

		if (mEvents.empty())
		{
			return false;
		}

		std::sort(mEvents.begin(), mEvents.end(), [](const MidiEvent &a, const MidiEvent &b)
		{
			return (a.tick != b.tick) ? (a.tick < b.tick) : (a.order < b.order);
		});

		mTotalTicks = std::max(curTick, mEvents.back().tick);
		return true;
	}

	void sendShortLocked(uint8_t status, uint8_t d1, uint8_t d2)
	{
		if (mMidiOut == nullptr)
		{
			return;
		}
		const DWORD msg = static_cast<DWORD>(status) | (static_cast<DWORD>(d1) << 8) | (static_cast<DWORD>(d2) << 16);
		midiOutShortMsg(mMidiOut, msg);
	}

	void resetChannelsLocked()
	{
		const float vol = std::clamp(mVolume.load(), 0.0f, 1.0f);
		for (uint8_t ch = 0; ch < 16; ch++)
		{
			mChannelVolumes[ch] = 100;
			sendShortLocked(static_cast<uint8_t>(0xB0u | ch), 123, 0); // All Notes Off
			sendShortLocked(static_cast<uint8_t>(0xB0u | ch), 121, 0); // Reset All Controllers
			const uint8_t scaledVol = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(100.0f * vol)), 0, 127));
			sendShortLocked(static_cast<uint8_t>(0xB0u | ch), 7, scaledVol);
		}
	}

	void playbackProc()
	{
		constexpr double UsPerTick = 1000000.0 / 120.0; // XMI fixed 120 Hz tick rate.

		do
		{
			{
				std::lock_guard<std::mutex> lock(mMidiMutex);
				resetChannelsLocked();
			}

			const auto startTime = std::chrono::steady_clock::now();
			for (const MidiEvent &ev : mEvents)
			{
				const auto targetTime = startTime + std::chrono::microseconds(static_cast<int64_t>(ev.tick * UsPerTick));
				while (!mQuit.load())
				{
					const auto now = std::chrono::steady_clock::now();
					if (now >= targetTime)
					{
						break;
					}
					const auto remaining = targetTime - now;
					const auto sleepDuration = (remaining > std::chrono::milliseconds(10)) ? std::chrono::milliseconds(10) : remaining;
					std::this_thread::sleep_for(sleepDuration);
				}

				if (mQuit.load())
				{
					break;
				}

				std::lock_guard<std::mutex> lock(mMidiMutex);
				const uint8_t high = ev.status & 0xF0u;
				const uint8_t ch = ev.status & 0x0Fu;
				if ((high == 0xB0u) && (ev.data1 == 7u))
				{
					mChannelVolumes[ch] = ev.data2;
					const float vol = std::clamp(mVolume.load(), 0.0f, 1.0f);
					const uint8_t scaled = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(static_cast<float>(ev.data2) * vol)), 0, 127));
					sendShortLocked(ev.status, 7u, scaled);
				}
				else
				{
					sendShortLocked(ev.status, ev.data1, ev.data2);
				}
			}

			if (!mQuit.load() && (mTotalTicks > mEvents.back().tick))
			{
				const auto endTime = startTime + std::chrono::microseconds(static_cast<int64_t>(mTotalTicks * UsPerTick));
				while (!mQuit.load() && (std::chrono::steady_clock::now() < endTime))
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
			}
		} while (mLoop && !mQuit.load());

		{
			std::lock_guard<std::mutex> lock(mMidiMutex);
			if (mMidiOut != nullptr)
			{
				for (uint8_t ch = 0; ch < 16; ch++)
				{
					sendShortLocked(static_cast<uint8_t>(0xB0u | ch), 123, 0);
				}
				midiOutReset(mMidiOut);
				midiOutClose(mMidiOut);
				mMidiOut = nullptr;
			}
		}

		mPlaying.store(false);
	}
#endif

public:
	~WindowsMidiPlayer()
	{
		this->stop();
	}

	bool start(const std::string &filename, float volume, bool loop)
	{
#ifdef _WIN32
		this->stop();

		Buffer<std::byte> fileBytes;
		if (!VFS::Manager::get().read(filename.c_str(), &fileBytes) || (fileBytes.getCount() <= 0))
		{
			return false;
		}

		if (!this->parseXmi(reinterpret_cast<const uint8_t*>(fileBytes.begin()), static_cast<size_t>(fileBytes.getCount())))
		{
			return false;
		}

		{
			std::lock_guard<std::mutex> lock(mMidiMutex);
			if (midiOutOpen(&mMidiOut, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
			{
				mMidiOut = nullptr;
				return false;
			}
		}

		mVolume.store(std::clamp(volume, 0.0f, 1.0f));
		mLoop = loop;
		mQuit.store(false);
		mPlaying.store(true);
		mThread = std::thread(&WindowsMidiPlayer::playbackProc, this);
		return true;
#else
		static_cast<void>(filename);
		static_cast<void>(volume);
		static_cast<void>(loop);
		return false;
#endif
	}

	void stop()
	{
#ifdef _WIN32
		mQuit.store(true);
		if (mThread.joinable())
		{
			mThread.join();
		}

		std::lock_guard<std::mutex> lock(mMidiMutex);
		if (mMidiOut != nullptr)
		{
			midiOutReset(mMidiOut);
			midiOutClose(mMidiOut);
			mMidiOut = nullptr;
		}
		mPlaying.store(false);
#endif
	}

	void setVolume(float volume)
	{
#ifdef _WIN32
		const float clamped = std::clamp(volume, 0.0f, 1.0f);
		mVolume.store(clamped);
		std::lock_guard<std::mutex> lock(mMidiMutex);
		if (mMidiOut != nullptr)
		{
			for (uint8_t ch = 0; ch < 16; ch++)
			{
				const uint8_t scaled = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(static_cast<float>(mChannelVolumes[ch]) * clamped)), 0, 127));
				sendShortLocked(static_cast<uint8_t>(0xB0u | ch), 7u, scaled);
			}
		}
#else
		static_cast<void>(volume);
#endif
	}

	bool isPlaying() const
	{
#ifdef _WIN32
		return mPlaying.load();
#else
		return false;
#endif
	}
};

AudioListenerState::AudioListenerState(const Double3 &position, const Double3 &forward, const Double3 &up)
	: position(position), forward(forward), up(up) { }

VocRepairSpan::VocRepairSpan()
{
	this->startIndex = -1;
	this->count = 0;
	this->replacementSample = 0;
}

AudioManager::AudioManager()
{
	mMusicVolume = 0.0f;
	mSfxVolume = 0.0f;
	mHasResamplerExtension = false;
	mResampler = -1;
	mIs3D = false;
}

AudioManager::~AudioManager()
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	this->stopMusic();
	this->stopSounds();
	this->soundInstancesPool.clear();
	mWindowsMidiPlayer.reset();

	MidiDevice::shutdown();

	ALCcontext *context = alcGetCurrentContext();
	if (context == nullptr)
	{
		return;
	}

	for (ALuint source : mFreeSources)
	{
		alDeleteSources(1, &source);
	}

	mFreeSources.clear();

	for (auto &pair : mSoundBuffers)
	{
		ALuint buffer = pair.second;
		alDeleteBuffers(1, &buffer);
	}

	mSoundBuffers.clear();

	ALCdevice *device = alcGetContextsDevice(context);
	alcMakeContextCurrent(nullptr);
	alcDestroyContext(context);
	alcCloseDevice(device);
}

bool AudioManager::tryLoadSoundBuffer(const std::string &soundFilename, ALuint *outBufferID)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	const std::string normalizedKey = NormalizeSoundKey(soundFilename);
	const auto existingIter = mSoundBuffers.find(normalizedKey);
	if (existingIter != mSoundBuffers.end())
	{
		if (outBufferID != nullptr)
		{
			*outBufferID = existingIter->second;
		}
		return true;
	}

	auto createSoundBuffer = [this, &normalizedKey, outBufferID](Span<uint8_t> pcmSamples, int sampleRate, ALenum format) -> bool
	{
		if ((format == 0) || (sampleRate <= 0) || (pcmSamples.getCount() <= 0))
		{
			return false;
		}

		// Clear OpenAL error.
		alGetError();

		ALuint bufferID = 0;
		alGenBuffers(1, &bufferID);

		const ALenum genStatus = alGetError();
		if ((genStatus != AL_NO_ERROR) || (bufferID == 0))
		{
			DebugLogWarningFormat("alGenBuffers() error 0x%x.", genStatus);
			return false;
		}

		// Find and repair any pre-defined bad samples. A mod should eventually do this.
		const auto repairIter = std::find_if(mVocRepairEntries.begin(), mVocRepairEntries.end(),
			[&normalizedKey](const VocRepairEntry &entry)
		{
			return entry.filename == normalizedKey;
		});

		if (repairIter != mVocRepairEntries.end())
		{
			const Span<const VocRepairSpan> repairSpans = repairIter->spans;
			for (const VocRepairSpan repairSpan : repairSpans)
			{
				uint8_t *spanBegin = pcmSamples.begin() + repairSpan.startIndex;
				uint8_t *spanEnd = spanBegin + repairSpan.count;
				if ((repairSpan.startIndex < 0) || (repairSpan.count < 0) || (spanEnd > pcmSamples.end()))
				{
					DebugLogErrorFormat("Invalid repair span for %s (byte index: %d, count: %d, byte: %d, .VOC size: %d).", repairIter->filename.c_str(), repairSpan.startIndex, repairSpan.count, repairSpan.replacementSample, pcmSamples.getCount());
					continue;
				}

				std::fill(spanBegin, spanEnd, repairSpan.replacementSample);
			}
		}

		alBufferData(bufferID, format, static_cast<const ALvoid*>(pcmSamples.begin()), static_cast<ALsizei>(pcmSamples.getCount()), static_cast<ALsizei>(sampleRate));
		const ALenum dataStatus = alGetError();
		if (dataStatus != AL_NO_ERROR)
		{
			DebugLogWarningFormat("alBufferData() error 0x%x for \"%s\".", dataStatus, normalizedKey.c_str());
			alDeleteBuffers(1, &bufferID);
			return false;
		}

		mSoundBuffers.emplace(normalizedKey, bufferID);
		if (outBufferID != nullptr)
		{
			*outBufferID = bufferID;
		}
		return true;
	};

	const std::string_view soundFilenameExtension = StringView::getExtension(soundFilename);
	const bool isVOC = StringView::caseInsensitiveEquals(soundFilenameExtension, "VOC");
	const bool isWAV = StringView::caseInsensitiveEquals(soundFilenameExtension, "WAV");

	if (isVOC)
	{
		VOCFile voc;
		if (!voc.init(soundFilename.c_str()) && ((normalizedKey == soundFilename) || !voc.init(normalizedKey.c_str())))
		{
			DebugLogErrorFormat("Couldn't init .VOC file \"%s\".", soundFilename.c_str());
			return false;
		}

		return createSoundBuffer(voc.getAudioData(), voc.getSampleRate(), AL_FORMAT_MONO8);
	}
	else if (isWAV)
	{
		// Read into a buffer since SDL_LoadWAV() can't take a VFS path.
		Buffer<std::byte> wavFileBytes;
		if (!VFS::Manager::get().read(soundFilename.c_str(), &wavFileBytes) &&
			((normalizedKey == soundFilename) || !VFS::Manager::get().read(normalizedKey.c_str(), &wavFileBytes)))
		{
			DebugLogErrorFormat("Couldn't read .WAV file \"%s\".", soundFilename.c_str());
			return false;
		}

		SDL_RWops *wavRWops = SDL_RWFromConstMem(wavFileBytes.begin(), wavFileBytes.getCount());
		constexpr SDL_bool shouldFreeRWops = SDL_TRUE;
		SDL_AudioSpec wavAudioSpec;
		uint8_t *wavSamples = nullptr;
		uint32_t wavLength = 0;
		if (SDL_LoadWAV_RW(wavRWops, shouldFreeRWops, &wavAudioSpec, &wavSamples, &wavLength) == nullptr)
		{
			DebugLogErrorFormat("Couldn't load .WAV file \"%s\" (%s).", soundFilename.c_str(), SDL_GetError());
			return false;
		}

		const int wavBitsPerSample = SDL_AUDIO_BITSIZE(wavAudioSpec.format);
		ALenum wavFormat = 0;
		if (wavAudioSpec.channels == 1)
		{
			wavFormat = (wavBitsPerSample == 8) ? AL_FORMAT_MONO8 : AL_FORMAT_MONO16;
		}
		else if (wavAudioSpec.channels == 2)
		{
			wavFormat = (wavBitsPerSample == 8) ? AL_FORMAT_STEREO8 : AL_FORMAT_STEREO16;
		}
		else
		{
			DebugLogErrorFormat("Unsupported .WAV channel count (%d) in \"%s\".", wavAudioSpec.channels, soundFilename.c_str());
		}

		const bool created = createSoundBuffer(Span<uint8_t>(wavSamples, wavLength), wavAudioSpec.freq, wavFormat);
		SDL_FreeWAV(wavSamples);
		return created;
	}

	return false;
}

void AudioManager::init(double musicVolume, double soundVolume, int maxChannels, int resamplingOption,
	bool is3D, const std::string &midiConfig, const std::string &audioDataPath)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	DebugLog("Initializing.");

	mMusicVolume = static_cast<float>(std::clamp(musicVolume, AudioManager::MIN_VOLUME, AudioManager::MAX_VOLUME));
	mSfxVolume = static_cast<float>(std::clamp(soundVolume, AudioManager::MIN_VOLUME, AudioManager::MAX_VOLUME));

#ifdef HAVE_WILDMIDI
	WildMidiDevice::init(midiConfig);
#else
	static_cast<void>(midiConfig);
#endif

	// Initialize OpenAL device and context.
	ALCdevice *device = alcOpenDevice(nullptr);
	if (device == nullptr)
	{
		DebugLogWarning("alcOpenDevice() error 0x" + String::toHexString(alGetError()) + ".");
		return;
	}

	ALCcontext *context = alcCreateContext(device, nullptr);
	if (context == nullptr)
	{
		DebugLogWarning("alcCreateContext() error 0x" + String::toHexString(alGetError()) + ".");
		return;
	}

	const ALCboolean success = alcMakeContextCurrent(context);
	if (success != AL_TRUE)
	{
		DebugLogWarning("alcMakeContextCurrent() error 0x" + String::toHexString(alGetError()) + ".");
		return;
	}

	mHasResamplerExtension = alIsExtensionPresent("AL_SOFT_source_resampler") != AL_FALSE;
	mResampler = mHasResamplerExtension ? GetAudioResamplingIndex(resamplingOption) : AudioManager::UNSUPPORTED_EXTENSION;
	mIs3D = is3D;

	// Generate sound sources.
	for (int i = 0; i < maxChannels; i++)
	{
		ALuint source = 0;
		alGenSources(1, &source);

		const ALenum status = alGetError();
		if (status != AL_NO_ERROR)
		{
			DebugLogWarning("alGenSources() error 0x" + String::toHexString(status) + ".");
			continue;
		}

		alSource3f(source, AL_POSITION, 0.0f, 0.0f, 0.0f);
		alSource3f(source, AL_DIRECTION, 0.0f, 0.0f, 0.0f);
		alSource3f(source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
		alSourcef(source, AL_GAIN, mSfxVolume);
		alSourcef(source, AL_PITCH, 1.0f);
		alSourcef(source, AL_ROLLOFF_FACTOR, DEFAULT_3D_ROLLOFF_FACTOR);
		alSourcef(source, AL_REFERENCE_DISTANCE, DEFAULT_3D_REFERENCE_DISTANCE);
		alSourcei(source, AL_LOOPING, AL_FALSE);
		alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);

		// Set resampling if the extension is supported.
		if (mHasResamplerExtension)
		{
			alSourcei(source, AL_SOURCE_RESAMPLER_SOFT, mResampler);
		}

		mFreeSources.emplace_back(source);
	}

	this->setMusicVolume(musicVolume);
	this->setSoundVolume(soundVolume);
	this->setListenerPosition(Double3::Zero);
	this->setListenerOrientation(Double3::UnitX, Double3::UnitY);

	// Load single-instance sounds file, a new feature with this engine since the one-sound-at-a-time limit no longer exists.
	TextLinesFile singleInstanceSoundsFile;
	const std::string singleInstanceSoundsFilename = "SingleInstanceSounds.txt";
	const std::string singleInstanceSoundsPath = audioDataPath + singleInstanceSoundsFilename;
	if (!singleInstanceSoundsFile.init(singleInstanceSoundsPath.c_str()))
	{
		DebugLogWarningFormat("Missing %s in \"%s\".", singleInstanceSoundsFilename.c_str(), audioDataPath.c_str());
	}

	for (int i = 0; i < singleInstanceSoundsFile.getLineCount(); i++)
	{
		mSingleInstanceSounds.emplace_back(NormalizeSoundKey(singleInstanceSoundsFile.getLine(i)));
	}

	// Load .VOC repair file, a temporary fix for annoying pops until a proper mod is available.
	TextLinesFile vocRepairFile;
	const std::string vocRepairFilename = "VocRepair.txt";
	const std::string vocRepairPath = audioDataPath + vocRepairFilename;
	if (!vocRepairFile.init(vocRepairPath.c_str()))
	{
		DebugLogWarningFormat("Missing %s in \"%s\".", vocRepairFilename.c_str(), audioDataPath.c_str());
	}

	for (int i = 0; i < vocRepairFile.getLineCount(); i++)
	{
		const std::string &entry = vocRepairFile.getLine(i);

		std::string vocFilename;
		VocRepairSpan vocRepairSpan;
		if (ProcessVocRepairLine(entry, &vocFilename, &vocRepairSpan))
		{
			vocFilename = NormalizeSoundKey(vocFilename);

			const auto existingIter = std::find_if(mVocRepairEntries.begin(), mVocRepairEntries.end(),
				[&vocFilename](const VocRepairEntry &entry)
			{
				return entry.filename == vocFilename;
			});

			if (existingIter == mVocRepairEntries.end())
			{
				VocRepairEntry newEntry;
				newEntry.filename = std::move(vocFilename);
				newEntry.spans.emplace_back(vocRepairSpan);
				mVocRepairEntries.emplace_back(std::move(newEntry));
			}
			else
			{
				existingIter->spans.emplace_back(vocRepairSpan);
			}
		}
	}

	// Load all sounds into memory.
	std::vector<std::string> soundFilenames;
	constexpr const char *soundFilenameExtensions[] = { "voc", "wav", };
	for (const char *extension : soundFilenameExtensions)
	{
		VFS::Manager &manager = VFS::Manager::get();
		std::vector<std::string> filenames = manager.listFilesWithExtension(extension);
		if (!filenames.empty())
		{
			soundFilenames.insert(soundFilenames.end(), std::make_move_iterator(filenames.begin()), std::make_move_iterator(filenames.end()));
		}
	}

	std::sort(soundFilenames.begin(), soundFilenames.end());
	const auto uniqueSoundIter = std::unique(soundFilenames.begin(), soundFilenames.end());
	soundFilenames.erase(uniqueSoundIter, soundFilenames.end());

	for (const std::string &soundFilename : soundFilenames)
	{
		this->tryLoadSoundBuffer(soundFilename, nullptr);
	}
}

double AudioManager::getMusicVolume() const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	return static_cast<double>(mMusicVolume);
}

double AudioManager::getSoundVolume() const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	return static_cast<double>(mSfxVolume);
}

bool AudioManager::hasResamplerExtension() const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	return mHasResamplerExtension;
}

bool AudioManager::soundExists(const std::string &filename) const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const std::string normalizedKey = NormalizeSoundKey(filename);
	if (mSoundBuffers.find(normalizedKey) != mSoundBuffers.end())
	{
		return true;
	}

	return VFS::Manager::get().open(filename.c_str()) != nullptr;
}

bool AudioManager::anyPlayingSounds(const std::string &filename) const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const std::string normalizedTarget = NormalizeSoundKey(filename);

	for (const SoundInstanceID soundInstID : this->soundInstancesPool.keys)
	{
		const SoundInstance &soundInst = this->soundInstancesPool.get(soundInstID);
		if (NormalizeSoundKey(soundInst.filename) != normalizedTarget)
		{
			continue;
		}

		if (this->isSoundPlaying(soundInstID))
		{
			return true;
		}
	}

	return false;
}

int AudioManager::getTotalPlayingSoundCount() const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	int count = 0;

	for (const SoundInstance &soundInst : this->soundInstancesPool.values)
	{
		if (alIsSource(soundInst.source) != AL_TRUE)
		{
			continue;
		}

		ALint sourceState = AL_STOPPED;
		alGetSourcei(soundInst.source, AL_SOURCE_STATE, &sourceState);
		if (sourceState != AL_PLAYING)
		{
			continue;
		}

		count++;
	}

	return count;
}

bool AudioManager::hasNextMusic() const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	return !mNextSong.empty();
}

bool AudioManager::isMusicPlaying() const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const bool isWildMidiPlaying = (mSongStream != nullptr) && mSongStream->isPlaying();
	const bool isWinMidiPlaying = (mWindowsMidiPlayer != nullptr) && mWindowsMidiPlayer->isPlaying();
	return isWildMidiPlaying || isWinMidiPlaying;
}

void AudioManager::setListenerPosition(const Double3 &position)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const ALfloat posX = static_cast<ALfloat>(position.x);
	const ALfloat posY = static_cast<ALfloat>(position.y);
	const ALfloat posZ = static_cast<ALfloat>(position.z);
	alListener3f(AL_POSITION, posX, posY, posZ);
}

void AudioManager::setListenerOrientation(const Double3 &forward, const Double3 &up)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	DebugAssert(forward.isNormalized());
	DebugAssert(up.isNormalized());

	const ALfloat orientation[] =
	{
		static_cast<ALfloat>(forward.x),
		static_cast<ALfloat>(forward.y),
		static_cast<ALfloat>(forward.z),
		static_cast<ALfloat>(up.x),
		static_cast<ALfloat>(up.y),
		static_cast<ALfloat>(up.z)
	};

	alListenerfv(AL_ORIENTATION, orientation);
}

void AudioManager::resetSource(ALuint source)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	alSourceRewind(source);
	alSourcei(source, AL_BUFFER, 0);
	alSource3f(source, AL_POSITION, 0.0f, 0.0f, 0.0f);
	alSource3f(source, AL_DIRECTION, 0.0f, 0.0f, 0.0f);
	alSource3f(source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
	alSourcef(source, AL_GAIN, mSfxVolume);
	alSourcef(source, AL_PITCH, 1.0f);
	alSourcef(source, AL_ROLLOFF_FACTOR, DEFAULT_3D_ROLLOFF_FACTOR);
	alSourcef(source, AL_REFERENCE_DISTANCE, DEFAULT_3D_REFERENCE_DISTANCE);
	alSourcei(source, AL_LOOPING, AL_FALSE);
	alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);

	if (mHasResamplerExtension)
	{
		alSourcei(source, AL_SOURCE_RESAMPLER_SOFT, mResampler);
	}
}

void AudioManager::playMusic(const std::string &filename, bool loop)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	if (StringView::caseInsensitiveEquals(mCurrentSong, filename) && this->isMusicPlaying())
	{
		return;
	}

	this->stopMusic();

	if (!mFreeSources.empty() && MidiDevice::isInited())
	{
		mCurrentMidiSong = MidiDevice::get().open(filename);
		if (mCurrentMidiSong != nullptr)
		{
			mSongStream = std::make_unique<OpenALStream>(&mFreeSources, mCurrentMidiSong.get());
			if (mSongStream->init(mFreeSources.front(), mMusicVolume, loop))
			{
				mFreeSources.pop_front();
				mSongStream->play();
				mCurrentSong = filename;
				DebugLog("Playing music " + filename + ".");
				return;
			}
			else
			{
				DebugLogWarning("Failed to init music stream " + filename + ".");
				mSongStream = nullptr;
				mCurrentMidiSong = nullptr;
			}
		}
	}

#ifdef _WIN32
	if (mWindowsMidiPlayer == nullptr)
	{
		mWindowsMidiPlayer = std::make_unique<WindowsMidiPlayer>();
	}

	if (mWindowsMidiPlayer->start(filename, mMusicVolume, loop))
	{
		mCurrentSong = filename;
		DebugLog("Playing music " + filename + " via Windows MIDI.");
		return;
	}
#endif

	DebugLogWarning("Failed to play music " + filename + ".");
}

void AudioManager::setMusic(const MusicDefinition *musicDef, const MusicDefinition *optMusicDef)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	if (optMusicDef != nullptr)
	{
		// Play optional music first and set the main music as the next music.
		mNextSong.clear();

		const std::string &optFilename = optMusicDef->filename;
		constexpr bool loop = false;
		this->playMusic(optFilename, loop);

		if (musicDef != nullptr)
		{
			mNextSong = musicDef->filename;
		}
	}
	else if (musicDef != nullptr)
	{
		// Play main music immediately.
		mNextSong.clear();

		const std::string &filename = musicDef->filename;
		constexpr bool loop = true;
		this->playMusic(filename, loop);
	}
	else
	{
		// No music to play.
		mNextSong.clear();
		this->stopMusic();
	}
}

void AudioManager::stopMusic()
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	if (mSongStream != nullptr)
	{
		mSongStream->stop();
	}

	mSongStream = nullptr;
	mCurrentMidiSong = nullptr;

	if (mWindowsMidiPlayer != nullptr)
	{
		mWindowsMidiPlayer->stop();
	}

	mCurrentSong.clear();
	mNextSong.clear();
}

void AudioManager::stopSounds()
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	std::vector<SoundInstanceID> oneShotInstsToDestroy;
	for (const SoundInstanceID soundInstID : this->soundInstancesPool.keys)
	{
		SoundInstance &soundInst = this->soundInstancesPool.get(soundInstID);
		if (alIsSource(soundInst.source) == AL_TRUE)
		{
			this->resetSource(soundInst.source);
			mFreeSources.push_front(soundInst.source);
			soundInst.source = INVALID_SOURCE;
		}

		if (soundInst.isOneShot)
		{
			oneShotInstsToDestroy.emplace_back(soundInstID);
		}
	}

	for (const SoundInstanceID soundInstID : oneShotInstsToDestroy)
	{
		this->soundInstancesPool.free(soundInstID);
	}
}

void AudioManager::setMusicVolume(double percent)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	mMusicVolume = static_cast<float>(percent);

	if (mSongStream != nullptr)
	{
		mSongStream->setVolume(mMusicVolume);
	}

	if (mWindowsMidiPlayer != nullptr)
	{
		mWindowsMidiPlayer->setVolume(mMusicVolume);
	}
}

void AudioManager::setSoundVolume(double percent)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	mSfxVolume = static_cast<float>(percent);

	for (const ALuint source : mFreeSources)
	{
		alSourcef(source, AL_GAIN, mSfxVolume);
	}

	for (const SoundInstance &soundInst : this->soundInstancesPool.values)
	{
		if (alIsSource(soundInst.source) == AL_TRUE)
		{
			alSourcef(soundInst.source, AL_GAIN, mSfxVolume);
		}
	}
}

void AudioManager::setResamplingOption(int resamplingOption)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	DebugAssert(mHasResamplerExtension);
	mResampler = GetAudioResamplingIndex(resamplingOption);

	for (const ALuint source : mFreeSources)
	{
		alSourcei(source, AL_SOURCE_RESAMPLER_SOFT, mResampler);
	}

	for (const SoundInstance &soundInst : this->soundInstancesPool.values)
	{
		if (alIsSource(soundInst.source) == AL_TRUE)
		{
			alSourcei(soundInst.source, AL_SOURCE_RESAMPLER_SOFT, mResampler);
		}
	}
}

void AudioManager::set3D(bool is3D)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	// Any future game world sounds will base their playback on this value.
	mIs3D = is3D;
}

void AudioManager::updateSources()
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	// Recycle sources of finished sound instances, destroying the instance if they are one-shot.
	std::vector<SoundInstanceID> soundInstsToDestroy;
	for (const SoundInstanceID soundInstID : this->soundInstancesPool.keys)
	{
		SoundInstance &soundInst = this->soundInstancesPool.get(soundInstID);
		if (alIsSource(soundInst.source) != AL_TRUE)
		{
			if (soundInst.isOneShot)
			{
				soundInstsToDestroy.emplace_back(soundInstID);
			}
			continue;
		}

		ALint sourceState = AL_STOPPED;
		alGetSourcei(soundInst.source, AL_SOURCE_STATE, &sourceState);
		if (sourceState != AL_STOPPED)
		{
			continue;
		}

		this->resetSource(soundInst.source);
		mFreeSources.push_front(soundInst.source);
		soundInst.source = INVALID_SOURCE;

		if (soundInst.isOneShot)
		{
			soundInstsToDestroy.emplace_back(soundInstID);
		}
	}

	for (const SoundInstanceID soundInstID : soundInstsToDestroy)
	{
		this->soundInstancesPool.free(soundInstID);
	}

	// Check for staged music.
	if (this->hasNextMusic() && !this->isMusicPlaying())
	{
		const std::string nextSong = mNextSong;
		mNextSong.clear();

		// Assume that the next music always loops.
		constexpr bool loop = true;
		this->playMusic(nextSong, loop);
	}
}

void AudioManager::updateListener(const AudioListenerState &listenerState)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	this->setListenerPosition(listenerState.position);
	this->setListenerOrientation(listenerState.forward, listenerState.up);
}

SoundInstanceID AudioManager::allocateSound(const std::string &filename, bool isOneShot, bool is3D)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const SoundInstanceID instID = this->soundInstancesPool.alloc();
	if (instID < 0)
	{
		DebugLogErrorFormat("Couldn't allocate sound instance ID for \"%s\".", filename.c_str());
		return -1;
	}

	SoundInstance &inst = this->soundInstancesPool.get(instID);
	inst.init(filename, isOneShot, is3D);
	return instID;
}

SoundInstanceID AudioManager::allocateSound(const std::string &filename)
{
	constexpr bool isOneShot = false;
	constexpr bool is3D = false;
	return this->allocateSound(filename, isOneShot, is3D);
}

void AudioManager::freeSound(SoundInstanceID instID)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	SoundInstance &inst = this->soundInstancesPool.get(instID);

	if (alIsSource(inst.source) == AL_TRUE)
	{
		this->resetSource(inst.source);
		mFreeSources.push_front(inst.source);
		inst.source = INVALID_SOURCE;
	}

	this->soundInstancesPool.free(instID);
}

double AudioManager::getSoundTotalSeconds(const std::string &filename) const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	const std::string normalizedKey = NormalizeSoundKey(filename);
	const auto iter = mSoundBuffers.find(normalizedKey);
	if (iter == mSoundBuffers.end())
	{
		DebugLogWarningFormat("Missing sound \"%s\" for duration lookup.", filename.c_str());
		return 0.0;
	}

	const ALuint bufferID = iter->second;
	ALint sizeBytes = 0;
	ALint frequency = 0;
	ALint channels = 0;
	ALint bits = 0;
	alGetBufferi(bufferID, AL_SIZE, &sizeBytes);
	alGetBufferi(bufferID, AL_FREQUENCY, &frequency);
	alGetBufferi(bufferID, AL_CHANNELS, &channels);
	alGetBufferi(bufferID, AL_BITS, &bits);

	const int bytesPerSecond = frequency * channels * (bits / 8);
	if (bytesPerSecond <= 0)
	{
		return 0.0;
	}

	return static_cast<double>(sizeBytes) / static_cast<double>(bytesPerSecond);
}

double AudioManager::getSoundTotalSeconds(SoundInstanceID instID) const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const SoundInstance &soundInst = this->soundInstancesPool.get(instID);
	if (alIsSource(soundInst.source) != AL_TRUE)
	{
		return this->getSoundTotalSeconds(soundInst.filename);
	}

	if (alIsExtensionPresent("AL_SOFT_source_length") != AL_FALSE)
	{
		ALfloat seconds = 0.0f;
		alGetSourcef(soundInst.source, AL_SEC_LENGTH_SOFT, &seconds);
		return static_cast<double>(seconds);
	}

	return this->getSoundTotalSeconds(soundInst.filename);
}

double AudioManager::getSoundCurrentSeconds(SoundInstanceID instID) const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const SoundInstance &soundInst = this->soundInstancesPool.get(instID);
	if (alIsSource(soundInst.source) != AL_TRUE)
	{
		return 0.0;
	}

	ALfloat seconds = 0.0f;
	alGetSourcef(soundInst.source, AL_SEC_OFFSET, &seconds);
	return static_cast<double>(seconds);
}

bool AudioManager::isSoundPlaying(SoundInstanceID instID) const
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const SoundInstance &soundInst = this->soundInstancesPool.get(instID);
	if (alIsSource(soundInst.source) != AL_TRUE)
	{
		return false;
	}

	ALint state = AL_STOPPED;
	alGetSourcei(soundInst.source, AL_SOURCE_STATE, &state);
	return state == AL_PLAYING;
}

void AudioManager::setSoundPosition(SoundInstanceID instID, const Double3 &position)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const SoundInstance &soundInst = this->soundInstancesPool.get(instID);
	if ((alIsSource(soundInst.source) != AL_TRUE) || !soundInst.is3D || !mIs3D)
	{
		return;
	}

	const ALfloat posX = static_cast<ALfloat>(position.x);
	const ALfloat posY = static_cast<ALfloat>(position.y);
	const ALfloat posZ = static_cast<ALfloat>(position.z);
	alSource3f(soundInst.source, AL_POSITION, posX, posY, posZ);
}

bool AudioManager::playSoundInternal(SoundInstanceID instID, const Double3 *optPosition)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);

	SoundInstance &soundInst = this->soundInstancesPool.get(instID);
	const std::string &soundFilename = soundInst.filename;
	const std::string normalizedKey = NormalizeSoundKey(soundFilename);
	const bool effective3D = soundInst.is3D && mIs3D;

	if (alIsSource(soundInst.source) != AL_TRUE)
	{
		const bool isSingleInstance = std::find(mSingleInstanceSounds.begin(), mSingleInstanceSounds.end(), normalizedKey) != mSingleInstanceSounds.end();
		int playingSameCount = 0;
		for (const SoundInstanceID otherInstID : this->soundInstancesPool.keys)
		{
			if (otherInstID == instID)
			{
				continue;
			}
			const SoundInstance &otherInst = this->soundInstancesPool.get(otherInstID);
			if ((NormalizeSoundKey(otherInst.filename) == normalizedKey) && this->isSoundPlaying(otherInstID))
			{
				playingSameCount++;
			}
		}

		const int maxSimultaneousSame = isSingleInstance ? 1 : (soundInst.isOneShot ? 2 : 8);
		if (playingSameCount >= maxSimultaneousSame)
		{
			return false;
		}

		if (soundInst.isOneShot)
		{
			const auto now = std::chrono::steady_clock::now();
			const auto lastIter = mLastOneShotTimes.find(normalizedKey);
			if (lastIter != mLastOneShotTimes.end())
			{
				const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastIter->second).count();
				if (elapsedMs < 120)
				{
					return false;
				}
			}
			mLastOneShotTimes[normalizedKey] = now;
		}

		ALuint samplesBuffer = 0;
		if (!this->tryLoadSoundBuffer(soundFilename, &samplesBuffer))
		{
			DebugLogErrorFormat("Expected sound file \"%s\" to be loaded.", soundFilename.c_str());
			return false;
		}

		if (mFreeSources.empty())
		{
			DebugLogWarningFormat("No free sources to play sound \"%s\".", soundFilename.c_str());
			return false;
		}

		soundInst.source = mFreeSources.back();
		mFreeSources.pop_back();

		alSourcei(soundInst.source, AL_BUFFER, static_cast<ALint>(samplesBuffer));
		alSourcef(soundInst.source, AL_GAIN, mSfxVolume);
		alSourcef(soundInst.source, AL_PITCH, 1.0f);
		alSourcei(soundInst.source, AL_LOOPING, AL_FALSE);
		alSourcei(soundInst.source, AL_SOURCE_RELATIVE, effective3D ? AL_FALSE : AL_TRUE);
		alSourcef(soundInst.source, AL_ROLLOFF_FACTOR, effective3D ? DEFAULT_3D_ROLLOFF_FACTOR : 0.0f);
		alSourcef(soundInst.source, AL_REFERENCE_DISTANCE, DEFAULT_3D_REFERENCE_DISTANCE);

		if (effective3D && (optPosition != nullptr))
		{
			alSource3f(soundInst.source, AL_POSITION,
				static_cast<ALfloat>(optPosition->x),
				static_cast<ALfloat>(optPosition->y),
				static_cast<ALfloat>(optPosition->z));
		}
		else
		{
			alSource3f(soundInst.source, AL_POSITION, 0.0f, 0.0f, 0.0f);
		}

		if (mHasResamplerExtension)
		{
			alSourcei(soundInst.source, AL_SOURCE_RESAMPLER_SOFT, mResampler);
		}
	}
	else
	{
		alSourceRewind(soundInst.source);
		if (effective3D && (optPosition != nullptr))
		{
			alSource3f(soundInst.source, AL_POSITION,
				static_cast<ALfloat>(optPosition->x),
				static_cast<ALfloat>(optPosition->y),
				static_cast<ALfloat>(optPosition->z));
		}
	}

	alSourcePlay(soundInst.source);
	return true;
}

void AudioManager::playSound(SoundInstanceID instID)
{
	this->playSoundInternal(instID, nullptr);
}

void AudioManager::pauseSound(SoundInstanceID instID)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const SoundInstance &soundInst = this->soundInstancesPool.get(instID);
	if (alIsSource(soundInst.source) == AL_TRUE)
	{
		alSourcePause(soundInst.source);
	}
}

void AudioManager::stopSound(SoundInstanceID instID)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	const SoundInstance &soundInst = this->soundInstancesPool.get(instID);
	if (alIsSource(soundInst.source) == AL_TRUE)
	{
		alSourceStop(soundInst.source);
	}
}

void AudioManager::playSoundOneShot(const std::string &filename, const Double3 &position)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	constexpr bool isOneShot = true;
	constexpr bool is3D = true;
	const SoundInstanceID instID = this->allocateSound(filename, isOneShot, is3D);
	if (instID < 0)
	{
		DebugLogWarningFormat("Couldn't play one-shot sound \"%s\".", filename.c_str());
		return;
	}

	if (!this->playSoundInternal(instID, &position))
	{
		this->freeSound(instID);
	}
}

void AudioManager::playSoundOneShot(const std::string &filename)
{
	std::lock_guard<std::recursive_mutex> lock(mMutex);
	constexpr bool isOneShot = true;
	constexpr bool is3D = false;
	const SoundInstanceID instID = this->allocateSound(filename, isOneShot, is3D);
	if (instID < 0)
	{
		DebugLogWarningFormat("Couldn't play one-shot sound \"%s\".", filename.c_str());
		return;
	}

	if (!this->playSoundInternal(instID, nullptr))
	{
		this->freeSound(instID);
	}
}
