/*
 * Skin flatPlus: A plugin for the Video Disk Recorder
 *
 * See the README file for copyright information and how to reach the author.
 *
 * $Id$
 */
#include "./imagecache.h"

#include <vdr/channels.h>
#include <vdr/plugin.h>

#include "./config.h"
#include "./fontcache.h"
#include "./imageloader.h"

#ifndef VDRLOGO
#define VDRLOGO "vdrlogo_default"
#endif

extern class cFlatConfig Config;   // Defined in flat.cpp
extern bool g_LogoBgOverwrite;     // Defined in baserender.cpp

cImageCache::cImageCache()
    : ImageCache(kMaxImageCache),  // Initialize vector with fixed size
      IconCache(kMaxIconCache), m_ReverseImageIndex(kMaxImageCache),  // Reverse index: slot -> ImageKey
      m_ReverseIconIndex(kMaxIconCache) {}

cImageCache::~cImageCache() = default;

void cImageCache::Create() {
    // Reset Image and Icon caches to default empty state
    // The Clear() method already performs the necessary reset for each ImageData element,
    // making it suitable for initializing the cache to an empty state.
    Clear();

    // m_InsertIndex and m_InsertIconIndex are already set to 0 by Clear()
    // but explicitly setting them here ensures clarity if Clear() logic changes.
    m_InsertIndex = 0;
    m_InsertIconIndex = 0;
}

void cImageCache::Clear() {
    // std::unique_ptr handles memory deallocation automatically when ImageData objects are destroyed
    // or overwritten. To explicitly clear and reset, we can re-initialize or reset unique_ptrs.
    // For a full clear, simply re-creating the vectors or resetting each unique_ptr is effective.
    for (auto &data : ImageCache) {
        data.Image.reset();  // Release ownership and delete the managed object
        data.Name = "";
        data.Width = -1;
        data.Height = -1;
    }
    for (auto &data : IconCache) {
        data.Image.reset();  // Release ownership and delete the managed object
        data.Name = "";
        data.Width = -1;
        data.Height = -1;
    }

    m_ImageIndex.clear();
    m_IconIndex.clear();
    m_PathCache.clear();
    m_PathBaseCache.clear();

    m_ReverseImageIndex.assign(kMaxImageCache, ImageKey {});
    m_ReverseIconIndex.assign(kMaxIconCache, ImageKey {});

    m_InsertIndex = 0;
    m_InsertIconIndex = 0;
    m_PathInsertIndexBase = 0;
}

bool cImageCache::ResolvePath(const std::string &Key, cString &Out) const {
    const auto it {m_PathCache.find(Key)};
    if (it == m_PathCache.end()) return false;

    Out = it->second;
    return true;
}

void cImageCache::CacheResolvedPath(const std::string &Key, const cString &Path) {
    if (m_PathCache.size() >= kMaxPathCache) {
        // Keep the entries computed after preloading (see PreLoadImage) and drop the rest,
        // mirroring how the image cache preserves its preloaded base on overflow.
        dsyslog("flatPlus: cImageCache::CacheResolvedPath() cache full (%ld), keeping %ld pre loaded path entries",
                m_PathCache.size(), m_PathInsertIndexBase);
        m_PathCache = m_PathBaseCache;
    }
    m_PathCache[Key] = Path;
}

static std::string_view BaseNameFromCacheName(std::string_view full) {
    const std::size_t lastSlash {full.find_last_of('/')};
    return (lastSlash != std::string_view::npos) ? full.substr(lastSlash + 1) : full;
}

cImage *cImageCache::GetImage(const cString &Name, int Width, int Height, bool IsIcon) const {
    const ImageKey key {Name, static_cast<int16_t>(Width), static_cast<int16_t>(Height)};

    auto &index = IsIcon ? m_IconIndex : m_ImageIndex;
    const auto it {index.find(key)};
    if (it != index.end()) {
        const std::size_t slot {it->second};
        const auto &cache {IsIcon ? IconCache : ImageCache};
        if (slot < cache.size()) {
            const ImageData &data {cache[slot]};
            if (data.Image && data.Width == Width && data.Height == Height &&
                std::strcmp(*data.Name, *Name) == 0) {
                return data.Image.get();
            }
        }
    }

    // Fallback to linear search if not found in index
#ifdef DEBUGFUNCSCALL
    dsyslog("flatPlus: cImageCache::GetImage() Not found in index, performing linear search for %s (%dx%d)", *Name,
            Width, Height);
#endif
    const auto &cache {IsIcon ? IconCache : ImageCache};
    for (std::size_t slot {0}; slot < cache.size(); ++slot) {
        const ImageData &data {cache[slot]};
        if (data.Image && data.Width == Width && data.Height == Height &&
            std::strcmp(*data.Name, *Name) == 0) {
            // Cache the result in the index for future O(1) lookups
#ifdef DEBUGFUNCSCALL
            dsyslog(
                "flatPlus: cImageCache::GetImage() Found in linear search, caching index for %s (%dx%d) at slot %ld",
                *Name, Width, Height, slot);
#endif
            index[key] = slot;
            return data.Image.get();
        }
    }

    return nullptr;
}

void cImageCache::InsertImage(cImage *Image, const cString &Name, int Width, int Height, bool IsIcon) {
    if (!Image) return;

    if (IsIcon) {
        const std::size_t slot {m_InsertIconIndex};

        // Remove any previous mapping that points to the slot we are about to overwrite.
        // O(1) via the reverse index instead of a linear scan of m_IconIndex.
        const ImageKey &oldKey {m_ReverseIconIndex[slot]};
        if (oldKey.Width != -1) { m_IconIndex.erase(oldKey); }

        InsertIntoCache(IconCache.data(), m_InsertIconIndex, kMaxIconCache, m_InsertIconIndexBase, Image, Name,
                         Width, Height);

        const ImageKey key {Name, static_cast<int16_t>(Width), static_cast<int16_t>(Height)};
        m_ReverseIconIndex[slot] = key;
        m_IconIndex[key] = slot;
    } else {
        const std::size_t slot {m_InsertIndex};

        // Remove any previous mapping that points to the slot we are about to overwrite.
        // O(1) via the reverse index instead of a linear scan of m_ImageIndex.
        const ImageKey &oldKey {m_ReverseImageIndex[slot]};
        if (oldKey.Width != -1) { m_ImageIndex.erase(oldKey); }

        InsertIntoCache(ImageCache.data(), m_InsertIndex, kMaxImageCache, m_InsertIndexBase, Image, Name, Width,
                         Height);

        const ImageKey key {Name, static_cast<int16_t>(Width), static_cast<int16_t>(Height)};
        m_ReverseImageIndex[slot] = key;
        m_ImageIndex[key] = slot;
    }
}

void cImageCache::InsertIntoCache(ImageData *Cache, std::size_t &InsertIndex, const std::size_t MaxSize,
                                   std::size_t BaseIndex, cImage *Image, const cString &Name, int Width,
                                   int Height) {
#ifdef DEBUGFUNCSCALL
    dsyslog("flatPlus: cImageCache::InsertIntoCache() Inserting %s (%dx%d) at slot %ld", *Name, Width, Height,
            InsertIndex);
#endif

    Cache[InsertIndex].Image = std::unique_ptr<cImage>(Image);
    Cache[InsertIndex].Name = Name;
    Cache[InsertIndex].Width = Width;
    Cache[InsertIndex].Height = Height;

    if (++InsertIndex >= MaxSize) {
        isyslog("flatPlus: Cache overflow, increase Cachesize (%ld)", MaxSize);
        isyslog("flatPlus: Refilling cache keeping %ld pre loaded images", BaseIndex);
        InsertIndex = BaseIndex;  // Keep pre-loaded images. Keep old images until they are overwritten by new ones.
    }
}

// Remove an image from the imagecache by its base filename (ignoring path). Used for removing a channel logo.
bool cImageCache::RemoveFromCache(const cString &Name) {
    // Preserve old behavior: remove entries by base filename (ignoring path)
    const std::string_view svName {*Name};
    bool removedAny {false};

    for (std::size_t slot {0}; slot < ImageCache.size(); ++slot) {
        auto &data {ImageCache[slot]};
        if (!data.Image) continue;

        std::string_view fullName {*data.Name};
        const std::string_view baseName {BaseNameFromCacheName(fullName)};
        if (baseName != svName) continue;

        const ImageKey key {data.Name, data.Width, data.Height};
        m_ImageIndex.erase(key);
        m_ReverseImageIndex[slot] = ImageKey {};

        dsyslog("flatPlus: RemoveFromCache: %s", *data.Name);
        data.Image.reset();
        data.Name = "";
        data.Width = -1;
        data.Height = -1;

        removedAny = true;
    }

    // Invalidate logo path resolution entries so a re-added logo is re-probed on disk instead of being served from a
    // stale (possibly negative) cache entry. This is intentionally broad (all 'L' entries): RLFC is a rare admin
    // command and may be used precisely to force a refresh when a logo file was added/replaced on disk.
    for (auto it {m_PathCache.begin()}; it != m_PathCache.end();) {
        if (!it->first.empty() && it->first.front() == 'L')
            it = m_PathCache.erase(it);
        else
            ++it;
    }

    return removedAny;
}

// Preload images and icons
// This function is called at startup to load images and icons into the cache to speed up the display of the menu and
// other components.
// Instead of creating temporary cFlatDisplay* objects (which call CreateOsd() and can segfault during plugin init),
// this function receives the OSD dimensions directly, computes the margins/font metrics itself, and calls ImgLoader
// directly. This guarantees that images are indexed at the same dimensions used for the first render.
void cImageCache::PreLoadImage(int width, int height, cImageLoader &imgLoader) {
    cTimeMs Timer;
#ifdef DEBUGFUNCSCALL
    dsyslog("flatPlus: PreLoadImage() OSD %dx%d", width, height);
#endif

    // --- Compute margins (same logic as cFlatBaseRender::SetMargins()) ---
    static constexpr int kMinSize {3};
    const int SizeIncrease {static_cast<int>((width * (1.0 / 720.0)) + 0.5)};
    const int m_MarginItem {kMinSize + SizeIncrease};
    const int m_MarginItem2 {m_MarginItem * 2};

    // --- Compute font metrics (same logic as cFlatBaseRender constructor) ---
    const int m_FontHeight {FontCache.GetFontHeight(Setup.FontOsd, Setup.FontOsdSize)};
    const int m_FontSmlHeight {FontCache.GetFontHeight(Setup.FontSml, Setup.FontSmlSize)};

    // --- Compute top bar height ---
    const int fs {static_cast<int>(height * Config.TopBarFontSize + 0.5)};
    const int m_TopBarFontHeight {FontCache.GetFontHeight(Setup.FontOsd, fs)};
    const int m_TopBarFontSmlHeight {FontCache.GetFontHeight(Setup.FontOsd, fs / 2)};
    const int m_TopBarHeight {std::max(m_TopBarFontHeight, m_TopBarFontSmlHeight * 2)};

    // --- Compute channel logo height (same logic as cFlatDisplayChannel constructor) ---
    const int m_HeightImageLogo {m_FontHeight * 2 + m_FontSmlHeight * 2 + m_MarginItem};

    // ------------------------------------------------------------------
    // Channel preload (mirrors cFlatDisplayChannel::PreLoadImages())
    // ------------------------------------------------------------------
    const int ChannelHeight {m_HeightImageLogo - m_MarginItem2};
    int ImageBgWidth {static_cast<int>(ChannelHeight * 1.34f)};
    int ImageBgHeight {ChannelHeight};

    // Load 'logo_background' and determine if logo was found in channel logo path
    cImage *img {imgLoader.GetLogo("logo_background", ImageBgWidth, ImageBgHeight, true)};  // Miss is expected
    if (img) {
        g_LogoBgOverwrite = true;
    } else {
        img = imgLoader.GetIcon("logo_background", ImageBgWidth, ImageBgHeight);
    }

    if (img) {
        ImageBgHeight = img->Height();
        ImageBgWidth = img->Width();
    }
    imgLoader.GetIcon("radio", ImageBgWidth - 10, ImageBgHeight - 10);
    imgLoader.GetIcon("tv", ImageBgWidth - 10, ImageBgHeight - 10);

    // Preload channel logos
    // Merged with the channel icon preload below to avoid double iteration over channels
    /* uint16_t i {0};
    {
        LOCK_CHANNELS_READ;
        for (const cChannel *Channel {Channels->First()}; Channel && i < kLogoPreCache;
             Channel = Channels->Next(Channel)) {
            if (!Channel->GroupSep()) {
                img = imgLoader.GetLogo(Channel->Name(), ImageBgWidth - 4, ImageBgHeight - 4, true);
                if (img) ++i;
            }
        }
    } */

    const int kIconMaxSize {999};  // Arbitrary large size to ensure icons are loaded at their native size
    if (Config.ChannelIconsShow) {
        imgLoader.GetIcon("crypted", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("uncrypted", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("unknown_asp", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("43", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("169", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("169w", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("221", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("7680x4320", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("3840x2160", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("1920x1080", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("1440x1080", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("1280x720", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("960x720", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("704x576", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("720x576", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("544x576", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("528x576", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("480x576", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("352x576", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("unknown_res", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("uhd", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("hd", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("sd", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("audio_dolby", kIconMaxSize, m_FontSmlHeight);
        imgLoader.GetIcon("audio_stereo", kIconMaxSize, m_FontSmlHeight);

        // Audio tracks
        imgLoader.GetIcon("tracks_ac3", kIconMaxSize, m_FontHeight);
        imgLoader.GetIcon("tracks_stereo", kIconMaxSize, m_FontHeight);
    }

    // ------------------------------------------------------------------
    // Menu preload (mirrors cFlatDisplayMenu::PreLoadImages())
    // ------------------------------------------------------------------
    const int ImageHeight {m_FontHeight};
    const cString Path = cString::sprintf("%s/%s/menuIcons", *Config.IconPath, Setup.OSDTheme);
    std::string File {""};
    File.reserve(256);
    cString FileName {""};
    cReadDir d(*Path);
    if (!d.Ok()) {
        esyslog("flatPlus: PreLoadImage() Unable to read directory: %s", *Path);
    } else {
        struct dirent *e;
        while (e = d.Next()) {
            File = e->d_name;
            if (File.find("vdrlogo") == 0)  // Skip vdrlogo* files
                continue;
            FileName = cString::sprintf("menuIcons/%s", File.substr(0, File.find_last_of(".")).c_str());
            imgLoader.GetIcon(*FileName, ImageHeight - m_MarginItem2, ImageHeight - m_MarginItem2);
        }
    }

    if (Config.TopBarMenuIconShow)
        imgLoader.GetIcon(cString::sprintf("menuIcons/%s", VDRLOGO), kIconMaxSize, m_TopBarHeight - m_MarginItem2);

    imgLoader.GetIcon("menuIcons/blank", ImageHeight - m_MarginItem2, ImageHeight - m_MarginItem2);

    // Channel icons
    int MenuImageBgHeight {ImageHeight};
    int MenuImageBgWidth {static_cast<int>(ImageHeight * 1.34f)};
    cImage *MenuImg {imgLoader.GetLogoBg(MenuImageBgWidth, MenuImageBgHeight)};  // Load 'logo_background'
    if (MenuImg) {
        MenuImageBgHeight = MenuImg->Height();
        MenuImageBgWidth = MenuImg->Width();
    }
    // Iteration over channels: For logos and for icons. This is intentional to avoid double iteration in the logo
    // preload above.
    uint16_t j {0};
    {
        LOCK_CHANNELS_READ;
        for (const cChannel *Channel {Channels->First()}; Channel && j < kLogoPreCache;
             Channel = Channels->Next(Channel)) {
            if (!Channel->GroupSep()) {
                img = imgLoader.GetLogo(Channel->Name(), ImageBgWidth - 4, ImageBgHeight - 4, true);
                MenuImg = imgLoader.GetLogo(Channel->Name(), MenuImageBgWidth - 4, MenuImageBgHeight - 4, true);
                j += (MenuImg ? 1 : 0);
            }
        }
    }
    imgLoader.GetIcon("radio", MenuImageBgWidth - 10, MenuImageBgHeight - 10);
    imgLoader.GetIcon("changroup", MenuImageBgWidth - 10, MenuImageBgHeight - 10);
    imgLoader.GetIcon("tv", MenuImageBgWidth - 10, MenuImageBgHeight - 10);

    // Plugin icons
    for (std::size_t p {0};; ++p) {
        cString PluginName {""};
        cPlugin *plugin {cPluginManager::GetPlugin(p)};
        if (plugin) {
            if (!isempty(plugin->MainMenuEntry())) {
                PluginName = cString::sprintf("pluginIcons/%s", plugin->Name());
                imgLoader.GetIcon(*PluginName, ImageHeight - m_MarginItem2, ImageHeight - m_MarginItem2);
            }
        } else {
            break;
        }
    }

    // Top bar icons
    imgLoader.GetIcon("radio", kIconMaxSize, m_TopBarHeight - m_MarginItem2);
    imgLoader.GetIcon("changroup", kIconMaxSize, m_TopBarHeight - m_MarginItem2);
    imgLoader.GetIcon("tv", kIconMaxSize, m_TopBarHeight - m_MarginItem2);
    // Menu icons
    imgLoader.GetIcon("timerInactive", ImageHeight, ImageHeight);
    imgLoader.GetIcon("timerRecording", ImageHeight, ImageHeight);
    imgLoader.GetIcon("timerActive", ImageHeight, ImageHeight);
    imgLoader.GetIcon("timerRemote", ImageHeight, ImageHeight);
    imgLoader.GetIcon("timerRemoteVps", ImageHeight, ImageHeight);

    imgLoader.GetIcon("timer_full", ImageHeight, ImageHeight);
    imgLoader.GetIcon("timer_full_cur", ImageHeight, ImageHeight);
    imgLoader.GetIcon("timer_partial", ImageHeight, ImageHeight);
    imgLoader.GetIcon("vps", ImageHeight, ImageHeight);
    imgLoader.GetIcon("vps_cur", ImageHeight, ImageHeight);

    imgLoader.GetIcon("sd", ImageHeight, ImageHeight / 3);
    imgLoader.GetIcon("hd", ImageHeight, ImageHeight / 3);
    imgLoader.GetIcon("uhd", ImageHeight, ImageHeight / 3);
    imgLoader.GetIcon("PES", ImageHeight, ImageHeight / 3);

    imgLoader.GetIcon("folder", ImageHeight, ImageHeight);
    imgLoader.GetIcon("recording", ImageHeight, ImageHeight);
    imgLoader.GetIcon("recording_cutted", ImageHeight, static_cast<int>(ImageHeight * (2.0 / 3.0)));
    imgLoader.GetIcon("recording_cutted_cur", ImageHeight, static_cast<int>(ImageHeight * (2.0 / 3.0)));
    imgLoader.GetIcon("recording_new", ImageHeight, ImageHeight);
    imgLoader.GetIcon("recording_new_cur", ImageHeight, ImageHeight);
    imgLoader.GetIcon("recording_old", ImageHeight, ImageHeight);
    imgLoader.GetIcon("recording_old_cur", ImageHeight, ImageHeight);

    imgLoader.GetIcon("recording_new", m_FontSmlHeight, m_FontSmlHeight);
    imgLoader.GetIcon("recording_new_cur", m_FontSmlHeight, m_FontSmlHeight);
    imgLoader.GetIcon("recording_old", m_FontSmlHeight, m_FontSmlHeight);
    imgLoader.GetIcon("recording_old_cur", m_FontSmlHeight, m_FontSmlHeight);

    // Widget icons
    if (Config.MainMenuWidgetDVBDevicesShow) {
        imgLoader.GetIcon("widgets/dvb_devices", ImageHeight, ImageHeight - m_MarginItem2);
    }
    if (Config.MainMenuWidgetActiveTimerShow) {
        imgLoader.GetIcon("widgets/active_timers", ImageHeight, ImageHeight - m_MarginItem2);
        imgLoader.GetIcon("widgets/home", m_FontSmlHeight, m_FontSmlHeight);
        imgLoader.GetIcon("widgets/remotetimer", m_FontSmlHeight, m_FontSmlHeight);
    }
    if (Config.MainMenuWidgetLastRecShow) {
        imgLoader.GetIcon("widgets/last_recordings", ImageHeight, ImageHeight - m_MarginItem2);
    }
    if (Config.MainMenuWidgetTimerConflictsShow) {
        imgLoader.GetIcon("widgets/timer_conflicts", ImageHeight, ImageHeight - m_MarginItem2);
    }
    if (Config.MainMenuWidgetSystemInfoShow) {
        imgLoader.GetIcon("widgets/system_information", ImageHeight, ImageHeight - m_MarginItem2);
    }
    if (Config.MainMenuWidgetSystemUpdatesShow) {
        imgLoader.GetIcon("widgets/system_updates", ImageHeight, ImageHeight - m_MarginItem2);
    }
    if (Config.MainMenuWidgetTemperaturesShow) {
        imgLoader.GetIcon("widgets/temperatures", ImageHeight, ImageHeight - m_MarginItem2);
    }
    if (Config.MainMenuWidgetCommandShow) {
        imgLoader.GetIcon("widgets/command_output", ImageHeight, ImageHeight - m_MarginItem2);
    }
    if (Config.MainMenuWidgetWeatherShow) {
        imgLoader.GetIcon("widgets/weather", ImageHeight, ImageHeight - m_MarginItem2);
        imgLoader.GetIcon("widgets/umbrella", ImageHeight, ImageHeight - m_MarginItem2);
    }

    // ------------------------------------------------------------------
    // Replay preload (mirrors cFlatDisplayReplay::PreLoadImages())
    // ------------------------------------------------------------------
    static constexpr std::array<const char *, 8> replayIcons {"rewind",     "pause",     "play",     "forward",
                                                              "rewind_sel", "pause_sel", "play_sel", "forward_sel"};
    for (const auto &icon : replayIcons) {
        imgLoader.GetIcon(icon, m_FontHeight, m_FontHeight);
    }

    static constexpr uint32_t kCharCode {0x0030};  // U+0030 DIGIT ZERO
    const int GlyphSize {FontCache.GetGlyphSize(Setup.FontOsd, kCharCode, Setup.FontOsdSize)};
    static constexpr std::array<const char *, 4> replayIcons1 {"recording_pos", "recording_total",
                                                               "recording_cutted_extra", "recording_timeshift"};
    for (const auto &icon : replayIcons1) {
        imgLoader.GetIcon(icon, kIconMaxSize, GlyphSize);
    }

    static constexpr std::array<const char *, 5> replayIcons2 {"recording_untested_replay", "recording_ok_replay",
                                                               "recording_warning_replay", "recording_error_replay",
                                                               "timerRecording"};
    for (const auto &icon : replayIcons2) {
        imgLoader.GetIcon(icon, kIconMaxSize, m_FontSmlHeight);
    }

    static constexpr std::array<const char *, 22> replayIcons3 {
        {"43",          "169",     "169w",    "221",     "7680x4320",    "3840x2160",  "1920x1080", "1440x1080",
         "1280x720",    "960x720", "704x576", "720x576", "544x576",      "528x576",    "480x576",   "352x576",
         "unknown_res", "uhd",     "hd",      "sd",      "audio_stereo", "audio_dolby"}};
    for (const auto &icon : replayIcons3) {
        imgLoader.GetIcon(icon, kIconMaxSize, m_FontSmlHeight);
    }

    // ------------------------------------------------------------------
    // Volume preload (mirrors cFlatDisplayVolume::PreLoadImages())
    // ------------------------------------------------------------------
    imgLoader.GetIcon("mute", m_FontHeight, m_FontHeight);

    // ------------------------------------------------------------------
    // Preload complete, snapshot the cache state for overflow preservation
    // ------------------------------------------------------------------
    m_InsertIndexBase = GetCacheCount();
    m_InsertIconIndexBase = GetCacheCount(true);

    // Snapshot the path resolution cache so preloaded entries are preserved on overflow.
    m_PathBaseCache = m_PathCache;
    m_PathInsertIndexBase = m_PathCache.size();

    dsyslog("flatPlus: Imagecache pre loaded %ld images and %ld icons", m_InsertIndexBase, m_InsertIconIndexBase);
    dsyslog("flatPlus: Imagecache pre loaded %ld path cache entries", m_PathInsertIndexBase);
    dsyslog("flatPlus: Imagecache pre load images and icons time: %ld ms", Timer.Elapsed());
}
