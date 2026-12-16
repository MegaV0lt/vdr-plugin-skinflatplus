/*
 * Skin flatPlus: A plugin for the Video Disk Recorder
 *
 * See the README file for copyright information and how to reach the author.
 *
 * $Id$
 */
#include "./displaytracks.h"
#include "./flat.h"
#include "./fontcache.h"

cFlatDisplayTracks::cFlatDisplayTracks(const char *Title, int NumTracks, const char * const *Tracks) {
    CreateFullOsd();
    TopBarCreate();

    img_ac3 = ImgLoader.GetIcon("tracks_ac3", kIconMaxSize, m_FontHeight);
    img_stereo = ImgLoader.GetIcon("tracks_stereo", kIconMaxSize, m_FontHeight);

    m_Ac3Width = (img_ac3) ? img_ac3->Width() : 0;
    m_StereoWidth = (img_stereo) ? img_stereo->Width() : 0;

    m_ItemHeight = m_FontHeight + Config.MenuItemPadding + Config.decorBorderTrackSize * 2;
    m_CurrentIndex = -1;
    const int SpaceWidth2 {FontCache.GetStringWidth(m_FontName, m_FontHeight, " ") * 2};
    const int TitleWidth {FontCache.GetStringWidth(m_FontName, m_FontHeight, Title)};
    m_MaxItemWidth = TitleWidth + (SpaceWidth2);
    // qaa is the ISO 639-2 code reserved for local use that DVB uses for the original language.
    // If Tracks[i] is 'qaa' replace it with translated 'Original language'
    for (int16_t i {0}; i < NumTracks; ++i)
        m_MaxItemWidth =
            std::max(m_MaxItemWidth, (strcmp(Tracks[i], "qaa") == 0)
                                         ? FontCache.GetStringWidth(m_FontName, m_FontHeight, tr("Original language"))
                                         : m_Font->Width(Tracks[i]));

    const int ImgWidthMax {std::max(m_Ac3Width, m_StereoWidth)};
    const int HeaderWidth {TitleWidth + SpaceWidth2 + ImgWidthMax};
    m_MaxItemWidth += SpaceWidth2;
    m_MaxItemWidth = std::max(m_MaxItemWidth, HeaderWidth);

    ItemsHeight = (NumTracks + 1) * m_ItemHeight;
    const int left {(m_OsdWidth - m_MaxItemWidth) / 2};
    TopBarSetTitle(Title);

    const cRect TracksPixmapViewPort{left, m_OsdHeight - ItemsHeight - m_MarginItem, m_MaxItemWidth, ItemsHeight};
    TracksPixmap = CreatePixmap(m_Osd, "TracksPixmap", 1, TracksPixmapViewPort);
    TracksLogoPixmap = CreatePixmap(m_Osd, "TracksLogoPixmap", 1, TracksPixmapViewPort);
    PixmapClear(TracksPixmap);
    PixmapClear(TracksLogoPixmap);

    SetItem(Title, -1, false);

    for (int16_t i {0}; i < NumTracks; ++i)
        SetItem(strcmp(Tracks[i], "qaa") == 0 ? tr("Original language") : Tracks[i], i, false);
}

cFlatDisplayTracks::~cFlatDisplayTracks() {
    m_Osd->DestroyPixmap(TracksPixmap);
    m_Osd->DestroyPixmap(TracksLogoPixmap);
}

void cFlatDisplayTracks::SetItem(const char *Text, int Index, bool Current) {
    if (!TracksPixmap) return;

    if (Current) m_CurrentIndex = Index;

    const int y {(Index + 1) * m_ItemHeight};
    const auto [ColorFg, ColorBg] =
        Current      ? std::make_pair(Theme.Color(clrTrackItemCurrentFont), Theme.Color(clrTrackItemCurrentBg))
        : Index >= 0 ? std::make_pair(Theme.Color(clrTrackItemSelableFont), Theme.Color(clrTrackItemSelableBg))
                     : std::make_pair(Theme.Color(clrTrackItemFont), Theme.Color(clrTrackItemBg));

    const cString TextWithSpace {cString::sprintf(" %s ", Text)};
    TracksPixmap->DrawText(cPoint(0, y), TextWithSpace, ColorFg, ColorBg, m_Font, m_MaxItemWidth,
                           m_ItemHeight - Config.MenuItemPadding - Config.decorBorderTrackSize * 2,
                           (Index == -1) ? taLeft : taCenter);

    const int left {(m_OsdWidth - m_MaxItemWidth) / 2};
    const int top {m_OsdHeight - ItemsHeight - m_MarginItem + y};

    sDecorBorder ib {left,
                     top,
                     m_MaxItemWidth,
                     m_FontHeight,
                     Config.decorBorderTrackSize,
                     Config.decorBorderTrackType,
                     Config.decorBorderTrackFg,
                     Config.decorBorderTrackBg};
    if (Current) {
        ib.ColorFg = Config.decorBorderTrackCurFg;
        ib.ColorBg = Config.decorBorderTrackCurBg;
    } else if (Index >= 0) {
        ib.ColorFg = Config.decorBorderTrackSelFg;
        ib.ColorBg = Config.decorBorderTrackSelBg;
    }
    DecorBorderDraw(ib);
}

void cFlatDisplayTracks::SetTrack(int Index, const char * const *Tracks) {
    // qaa is the ISO 639-2 code reserved for local use that DVB uses for the original language.
    // If Tracks[Index] is 'qaa' replace it with translated 'Original language'
    if (m_CurrentIndex >= 0)
        SetItem(strcmp(Tracks[m_CurrentIndex], "qaa") == 0 ? tr("Original language") : Tracks[m_CurrentIndex],
                m_CurrentIndex, false);

    SetItem(strcmp(Tracks[Index], "qaa") == 0 ? tr("Original language") : Tracks[Index], Index, true);
}

void cFlatDisplayTracks::SetAudioChannel(int AudioChannel) {
    if (!TracksLogoPixmap) return;

    PixmapClear(TracksLogoPixmap);
    // From vdr: 0=stereo, 1=left, 2=right, -1=don't display the audio channel indicator.
    // From skinnopacity: -1 ac3, else stereo
    if (AudioChannel == -1 && img_ac3) {
        const int IconLeft {m_MaxItemWidth - m_Ac3Width - m_MarginItem};
        TracksLogoPixmap->DrawImage(cPoint(IconLeft, 0), *img_ac3);
    } else if (img_stereo) {
        const int IconLeft {m_MaxItemWidth - m_StereoWidth - m_MarginItem};
        TracksLogoPixmap->DrawImage(cPoint(IconLeft, 0), *img_stereo);
    }
    return;
}

void cFlatDisplayTracks::Flush() {
    TopBarUpdate();
    m_Osd->Flush();
}
