#pragma once

// The part of Apple's private WinRT player (AMP.Services, in AMP.Services.dll of AppleMusic.exe) that the kit calls,
// as plain numbers: interface identifiers and vtable slots. Portable on purpose: the Windows code (src/win/player/amp_player.cpp)
// calls these slots, and a Linux test (tests/player/player_model_tests.cpp) checks every slot against the method order of
// tests/data/apple/winmd/AMP.Services.txt, the list of types and methods read from AMP.Services.winmd.
//
// How a slot is found. A WinRT interface derives from IInspectable, whose 6 methods take slots 0 to 5 (QueryInterface,
// AddRef, Release, GetIids, GetRuntimeClassName, GetTrustLevel). The interface's own methods follow in the order of
// its MethodDef rows in the winmd, which is the order of the "methods:" line in AMP.Services.txt. So the method at
// position k (from 0) of that line sits in slot 6 + k.
//
// Interface identifiers. MIDL 3 derives the identifier of an interface without an explicit [uuid] from a hash of the
// interface's definition, its methods and their types included. A successful QueryInterface with the identifier below
// therefore means the interface still has the layout these slots assume; a new Apple Music version that changes the
// interface changes its identifier, and QueryInterface fails cleanly instead of calling a wrong slot.
//
// The identifiers come from AMExclusive (https://github.com/AntiOblivionis/AMExclusive, MIT, src/ApplePlayback.h),
// which declares them from the same metadata for Apple Music 1.1540.23042.0. Reused with the owner's permission. The
// 1.1792 ones are the GuidAttribute values of AMP.Services.winmd 1.1792.
//
// Never called: every FairPlay/DRM type (drm_guard.cpp). The player volume is set through IVolumeControl, not through
// IPlayer.SetVolumeAsync.

namespace ampify::amp {

inline constexpr int kInspectableSlots = 6;

// Interface identifiers (see above).
inline constexpr char kIidPlayerStatics[] = "34D100F9-0F0A-5980-8F04-7AF57FDB29B0";  // AMP.Services.IPlayerStatics
inline constexpr char kIidPlayerState[] = "BEFB99EB-336F-5199-9FB2-63635BC47319";  // ...CommonModels.IPlayerState
// IPlayer and INowPlayingItem change with Apple Music, and their identifiers with them. Each layout pairs an
// identifier with the slots that moved; the kit takes the first layout whose identifier QueryInterface accepts, newest
// Apple Music first. 1.1792 added SetPositionAsync overloads and methods at the end of INowPlayingItem, without moving
// a slot the kit calls. 1.1795 inserted IPlayer.EnsureObjectGraphAsync at slot 12 and four SeekToDate methods after
// the first SetPositionAsync, and INowPlayingItem.get_MaximumVideoResolution at slot 44 (tests/data/apple/winmd/1.1795/).
// The 1.1540 identifiers come from AMExclusive, which lists nothing past SetPositionAsync nor the item's cover and
// lyrics: that layout calls neither.
struct PlayerLayout {
    const char* iid;
    int playAsync;
    int pauseAsync;
    int skipPreviousAsync;
    int skipNextAsync;
    int setPositionAsync;
    int lyricsAsync;  // GetLyricsAsync, or -1 where the kit does not know it
};
struct NowPlayingItemLayout {
    const char* iid;
    int playQueueItemId;
    int lyricsInfo;     // -1 where the kit does not know it
    bool hasArtwork;    // get_Artwork and IArtwork are known for this version
};
inline constexpr PlayerLayout kPlayerLayouts[] = {
    {"17D33871-0F1A-5864-A0B3-4923C9D4AA79", 13, 14, 17, 18, 23, 55},  // AMP.Services.IPlayer, 1.1795
    {"F807B158-B2E7-5CF7-A512-8B0BE767DF1B", 12, 13, 16, 17, 22, 50},  // 1.1792
    {"958DA6F6-2E93-5BA7-B604-28DD57FEB8E0", 12, 13, 16, 17, 22, -1},  // 1.1540
};
inline constexpr NowPlayingItemLayout kNowPlayingItemLayouts[] = {
    {"EF795F24-429F-5D31-A8AF-D7CE387602F0", 46, 47, true},   // AMP.Services.CommonModels.INowPlayingItem, 1.1795
    {"2DC5F65C-28F6-58AA-87CF-E4A7DF9B9A4B", 45, 46, true},   // 1.1792
    {"E376ACB7-0569-56C5-8443-A288ACD362EA", 45, -1, false},  // 1.1540
};

// The cover and the lyrics of the item, in AMP.Services.winmd 1.1792 (the ids are the GuidAttribute values of
// IArtwork and ILyricsInfo). Nothing in the repository lists these two interfaces for 1.1540, so they are only read
// from an item that answers to the 1.1792 INowPlayingItem; a changed interface changes its identifier, and
// QueryInterface fails, so the field is skipped.
inline constexpr char kIidArtwork[] = "6F00C1EF-8302-5354-BD7E-8D1A943B4F0D";      // AMP.Services.CommonModels.IArtwork
inline constexpr char kIidLyricsInfo[] = "8DC3CA60-B650-5649-B901-D152B6C110F4";    // ...CommonModels.ILyricsInfo
// The lyrics view of the main window, the one place where Apple Music 1.1792 follows the song playing: its player
// item, its media session, the play bar's NowPlayingViewModel and even the view model's CurrentTime stay at 0, but the
// model's CurrentLine is the line Apple lights up. The view (found by class name) holds its model through x:Bind, no
// DataContext, and gives it with get_ViewModel; a line's StartTime is a TimeSpan (100 ns ticks). GuidAttribute values
// and method order read from AMP.UI.Views.winmd and AMP.Services.winmd 1.1792.
// 1.1795 added IsBlurEnabled before get_ViewModel. Newest first, as the player layouts above.
struct KaraokeLyricsViewLayout {
    const char* iid;
    int viewModel;
};
inline constexpr KaraokeLyricsViewLayout kKaraokeLyricsViewLayouts[] = {
    {"5624806D-DC72-5B58-AA8E-07F5FE7D4E1B", 22},  // 1.1795
    {"0DA7B411-6991-57FC-B8FE-6DE18C8E35E2", 20},  // 1.1792
};
inline constexpr char kIidKaraokeLyricsViewModel[] = "A454EA99-2DC3-540F-883A-05E1EB4FA2AE";
inline constexpr int kKaraokeLyricsViewModelCurrentLine = 6;
inline constexpr char kIidKaraokeLyricsLine[] = "AD6B009B-E221-5827-8A3B-85DC8B27DD87";
inline constexpr int kKaraokeLyricsLineStartTime = 17;
// The song's lines and their words, for apple.lyricsEmphasis (issue #16). Lines, Words and BackgroundWords are
// IObservableVector<T>, whose own slots are its events: they are read through IVector<T>, whose identifier is the UUID
// version 5 of "pinterface({913337e9-11a1-4345-a3a2-4e7f956e222d};rc(AMP.Services.CommonModels.KaraokeLyricsWord;
// {291c0608-078a-5ca2-bf99-7ba6eb1548eb}))" (see the collections below), and the same with KaraokeLyricsLine.
inline constexpr int kKaraokeLyricsViewModelLines = 12;
inline constexpr int kKaraokeLyricsLineWords = 19;
inline constexpr int kKaraokeLyricsLineText = 20;
inline constexpr int kKaraokeLyricsLinePutText = 21;
inline constexpr int kKaraokeLyricsLinePronunciationText = 24;
inline constexpr int kKaraokeLyricsLinePutPronunciationText = 25;
inline constexpr int kKaraokeLyricsLineBackgroundWords = 42;
inline constexpr int kKaraokeLyricsLinePronunciationWords = 43;
inline constexpr int kKaraokeLyricsLinePronunciationBackgroundWords = 44;
// IKaraokeLyricsWord (291C0608-078A-5CA2-BF99-7BA6EB1548EB): Apple's view reads this as a word starts.
inline constexpr int kKaraokeLyricsWordGetEmphasisEligible = 10;
inline constexpr int kKaraokeLyricsWordGetWord = 6;  // its text (src/win/lyrics/lyrics_words.cpp)
inline constexpr int kKaraokeLyricsWordPutWord = 7;
inline constexpr char kIidVectorOfKaraokeLyricsLine[] = "BF013A89-E4A0-54F7-A7BE-00FA56565B9B";
inline constexpr char kIidVectorOfKaraokeLyricsWord[] = "428207DD-26A4-5F5D-8399-FB06A57F38C5";
// The view of one line (AMP.UI.Views.KaraokeLyricsLine, a control) gives the start Apple bound it to, a TimeSpan:
// what tells apart a line sung twice in a row (apple.lyricsFill). AMP.UI.Views.winmd 1.1792.
inline constexpr char kIidKaraokeLyricsLineView[] = "BB160C7B-E826-523B-A5F9-1A44A4C0861B";
inline constexpr int kKaraokeLyricsLineViewStart = 22;

// AMP.UI.Controls.IVolumeControl (AMP.UI.Controls.winmd 1.1792): Level, a double, is the position of Apple's volume
// slider. Apple binds it both ways: setting it on the control makes Apple's own code set the player volume, and its
// slider, icon and volume menu follow. The player must have started.
inline constexpr char kIidVolumeControl[] = "3E70BA1E-A754-535B-85DF-D7B9B18C4137";
inline constexpr int kVolumeControlGetLevel = 8;
inline constexpr int kVolumeControlPutLevel = 9;

// AMP.UI.Views.IArtworkImage (AMP.UI.Views.winmd 1.1792): Artwork, the picture it shows, and ArtworkMaxSize, a
// Windows.Foundation.Size, the cap Apple puts on its covers (270 in the play bar).
inline constexpr char kIidArtworkImage[] = "8C023886-C0F0-52D8-9570-80BC6E9977C2";
inline constexpr int kArtworkImageGetArtwork = 6;
inline constexpr int kArtworkImagePutArtwork = 7;
inline constexpr int kArtworkImageGetMaxSize = 12;
inline constexpr int kArtworkImagePutMaxSize = 13;

// AMP.UI.Views.IUIBrokerStatics: GetImageSource(Artwork, Double effectivePixelScale, Double width, Double height) ->
// ImageSource, the loader Apple's own artwork images use, and GlobalDispatchActionAsync(Object action) ->
// IAsyncAction, how Apple runs one of its actions (an object with no runtime class name, not an ICommand), such as the
// display's GoToNowPlayingItemAction. 1.1795 inserted DispatchSegueOnClick before both (AMP.UI.Views.winmd 1.1792
// and 1.1795, signatures read with System.Reflection.Metadata).
inline constexpr char kClassUiBroker[] = "AMP.UI.Views.UIBroker";
struct UiBrokerLayout {
    const char* iid;
    int globalDispatchAction;
    int getImageSource;
};
inline constexpr UiBrokerLayout kUiBrokerLayouts[] = {
    {"D90A4976-0109-55FB-B1B8-EE1B87A074C8", 26, 35},  // 1.1795
    {"AC46998B-3672-56BA-BD84-3BC95C07A943", 25, 34},  // 1.1792
};
// Windows.Foundation.IUriRuntimeClass, from the Windows SDK (windows.foundation.h).
inline constexpr char kIidUriRuntimeClass[] = "9E365E57-48B2-4160-956F-C7385120BBFC";

// The play bar's display (NowPlayingControl#LCD) gives its view model with get_ViewModel; the model's
// GoToNowPlayingItemAction is the command of Apple's own "go to" entry, which opens the album of the song playing (a
// file of the library too). Read from AMP.UI.Views.winmd and AMP.Services.winmd 1.1792.
inline constexpr char kIidNowPlayingControl[] = "2FD25B8B-F2DF-51BF-B3A2-E5340CF53735";
inline constexpr int kNowPlayingControlViewModel = 10;
inline constexpr char kIidNowPlayingViewModel[] = "8F9C9348-3F61-5F38-8A37-D8FD4E71EAEE";
inline constexpr int kNowPlayingViewModelGoToItemAction = 10;

// The view around the sidebar (Sidebar#MainSidebar) gives its view model with get_ViewModel; the model's ItemInvoked(Object
// entry) is what Apple runs for a click on an entry: it opens the entry's page. Read from AMP.UI.Views.winmd and
// AMP.Services.winmd 1.1795; 1.1792 has the view under another identifier.
inline constexpr char kIidSidebar[] = "87A47D26-1D4C-5B2E-86A6-A4D367129B09";
inline constexpr int kSidebarViewModel = 29;
inline constexpr char kIidSidebarViewModel[] = "F596C583-6A04-5D46-AA86-18C590573AEE";
inline constexpr int kSidebarViewModelItemInvoked = 22;

// The play queue, in AMP.Services.winmd 1.1792 (GuidAttribute values; a run-time probe found the first two in Apple
// Music 1.1792). A section of PlayQueue.Sections is a PlayQueueSection that holds its entries
// (IComponentModelContainer); an entry is a PlayQueueItem, titled (ITitledComponent) and backed by a ContentDescriptor
// whose AdamId is the catalog id.
inline constexpr char kIidPlayQueueStatics[] = "1CF4C1E2-8DA2-5642-911B-6F68D69D9F68";  // AMP.Services.IPlayQueueStatics
inline constexpr char kIidPlayQueue[] = "5DA4729B-8546-5210-B8A2-066B11D68E8D";         // AMP.Services.IPlayQueue
inline constexpr char kIidPlayQueueSection[] = "D05888FD-5CD9-5DB6-98DE-D9C14F17529B";  // ...IPlayQueueSection
inline constexpr char kIidComponentModelContainer[] = "E4D9E42B-143E-55A0-B149-346A4AA1D6B4";  // CommonModels.
inline constexpr char kIidPlayQueueItem[] = "72FE9B2F-3DE1-5517-8F3D-EBAAFAFD2552";            // CommonModels.
inline constexpr char kIidTitledComponent[] = "29691940-53DC-5C20-942F-29EB78F38F1F";          // CommonModels.
inline constexpr char kIidContentDescriptorDriven[] = "0DB3EB30-B156-5201-AC4A-1326648C307B";  // CommonModels.
inline constexpr char kIidContentDescriptor[] = "659506EB-E228-5A4A-B8A4-0AF7125FB4E5";        // CommonModels.
inline constexpr char kIidLockup[] = "9FE979C2-14FE-57AF-AF3A-5A23505F16FF";                   // CommonModels.ILockup
inline constexpr char kIidSidebarItem[] = "AE303922-AC4F-5E53-9E2A-4430974E2E6A";              // CommonModels, 1.1795

// Collections of a given element type. A parameterized interface's identifier is the UUID version 5 of its signature
// in the WinRT namespace 11F47AD5-7B73-42C0-ABAE-878B1E16ADEE: in Python, uuid.uuid5(namespace,
// "pinterface({913337e9-11a1-4345-a3a2-4e7f956e222d};u8)") for IVector<UInt64>. IVector<IComponentModel> is one of
// the interfaces Apple Music 1.1792 lists for PlayQueue.Sections, with its IVectorView, IIterable and
// IObservableVector computed the same way.
inline constexpr char kIidVectorOfComponentModel[] = "2C559B4A-4165-5E91-86F1-CD3EC0884419";
// IVector, IVectorView, IIterable and IIterator of ContentDescriptor, whose default interface is IContentDescriptor:
// "rc(AMP.Services.CommonModels.ContentDescriptor;{659506eb-e228-5a4a-b8a4-0af7125fb4e5})". Checked in 1.1792: the
// list DeserializeContentDescriptors returns answers the view's identifier.
inline constexpr const char* kIidsContentDescriptorCollections[] = {
    "B8AEEAD4-B612-55FD-A620-A082982B5EED",  // IVector<ContentDescriptor>
    "93B17BA4-5AFC-59D6-A446-52372C919DB6",  // IVectorView<ContentDescriptor>
    "272DDCF0-4C0B-54D4-9743-F9D9E903D329",  // IIterable<ContentDescriptor>
    "CD283EDF-6F1B-564A-8C62-D10FF7DA1B35",  // IIterator<ContentDescriptor>
};
// Library playback, in AMP.Services.winmd 1.1792: the descriptors' statics, the
// playback arguments (StartOrQueuePlaybackArgs is activated with no parameters) and IActivationFactory.
inline constexpr char kIidContentDescriptorStatics[] = "B747953E-2EF9-5270-8448-42DC51DD0609";
inline constexpr char kIidStartOrQueuePlaybackArgs[] = "73EE8EAC-46B3-529D-96DF-3A268E3F8A06";
inline constexpr char kIidActivationFactory[] = "00000035-0000-0000-C000-000000000046";
// PlayOrQueueCommand.StartPlayback and ShuffleMode (Off 0, Tracks 1).
inline constexpr int kPlayOrQueueStartPlayback = 0;
inline constexpr int kPlayOrQueueQueueNext = 1;
inline constexpr int kPlayOrQueueQueueLater = 2;
inline constexpr int kShuffleOff = 0;
inline constexpr int kShuffleTracks = 1;
inline constexpr const char* kIidsUInt64Collections[] = {
    "CF4A637F-456A-5A47-A927-BCF07FC69901",  // IVector<UInt64>
    "23D156C7-7EF9-5096-AABA-1E6C9AB5CEB4",  // IVectorView<UInt64>
    "4B3A3229-7995-5F3C-B248-6C1F7E664F01",  // IIterable<UInt64>
    "C473ED96-76E3-5FF2-9435-47FEEBFE9539",  // IIterator<UInt64>
};

// Microsoft.UI.Xaml.Data (WinUI 3), which Apple Music's view models implement: INotifyPropertyChanged and its
// delegate. Source: CsWinRT, src/WinRT.Runtime/Interop/IID.g.cs (IID_MUX_INotifyPropertyChanged and
// IID_MUX_PropertyChangedEventHandler).
inline constexpr char kIidNotifyPropertyChanged[] = "90B17601-B065-586E-83D9-9ADC3A695284";
inline constexpr char kIidPropertyChangedHandler[] = "E3DE52F6-1E32-5DA6-BB2D-B5B6096C962D";

// Apple's progress line, in AMP.UI.Controls.winmd 1.1792 (GuidAttribute values of IScrubberControl and
// IScrubberControlStatics): the statics give the dependency properties of its track (TrackHeight and TrackRectRadius,
// Doubles) and thumb (ThumbVisibility, a Visibility). The instance interface only tells an element of that class.
inline constexpr char kIidScrubberControl[] = "CAADEFAD-5CAA-5920-B208-56A674247DAC";
inline constexpr char kIidScrubberControlStatics[] = "89DAA287-A18B-50D3-A979-4E957F02233A";

// Apple's own full-screen player, in AMP.UI.Views.winmd 1.1792 (GuidAttribute values of IFullScreenPlayerStatics and
// IFullScreenPlayer). The full-screen button of Apple's mini player shows the same object. Opened by
// Ampify.ui.applePlayer (src/win/player/apple_player.cpp).
inline constexpr char kFullScreenPlayerClass[] = "AMP.UI.Views.FullScreenPlayer";
inline constexpr char kIidFullScreenPlayerStatics[] = "4D31E252-6ACE-5007-9125-9AD55E79E5E6";
inline constexpr char kIidFullScreenPlayer[] = "98034843-19EB-5B19-8A3F-A1AEDEDD9727";

// Apple's mini player, in AMP.UI.Views.winmd 1.1792 (GuidAttribute values of IMiniPlayerStatics and IMiniPlayer): the
// object the artwork of the playback bar opens. Opened by Ampify.ui.miniPlayer (src/win/apple/mini_player_window.cpp).
inline constexpr char kMiniPlayerClass[] = "AMP.UI.Views.MiniPlayer";
inline constexpr char kIidMiniPlayerStatics[] = "73725FCF-EAB9-5408-9E38-8D694C96CFB3";
inline constexpr char kIidMiniPlayer[] = "5BCBEBFA-C49D-5FB2-BBC4-4BFE6F2247BB";

// The moving artwork behind Apple's players, in AMP.UI.Controls.winmd 1.1792 (GuidAttribute of IImmersionLockup), the
// same in 1.1795. Animated false holds it on its last frame (src/win/player/player_backdrop.cpp).
inline constexpr char kClassImmersionLockup[] = "AMP.UI.Controls.ImmersionLockup";
inline constexpr char kIidImmersionLockup[] = "3E747A87-6F6A-5F04-9576-46923101DC0F";

// The favourite state of the song playing and Apple's way to change it, in AMP.Services.winmd 1.1792 (read with
// winmdidl). The NowPlayingItem implements IItemStatusProvider; ActionHelper.CreateFavoriteOrSuggestLessAction(
// ContentDescriptor, Boolean isFavorited, Boolean isSuggestLess, Boolean ignoreSuggestLess, Boolean reportClickMetrics)
// gives one of Apple's actions, which UIBroker.GlobalDispatchActionAsync runs, as the "Favorite" entry of its menus does.
inline constexpr char kIidItemStatusProvider[] = "5E8D6C28-32B3-525B-8C3D-D4C4BC65BB5E";
inline constexpr char kClassActionHelper[] = "AMP.Services.CommonModels.ActionHelper";
// 1.1795 added CreatePlayerActionWithClickMetrics after CreateFavoriteOrSuggestLessAction, which keeps its slot.
inline constexpr const char* kIidsActionHelperStatics[] = {
    "C8BB4AE2-7FA2-5B08-B2DD-0FAB619173B7",  // 1.1795
    "69765FDD-B278-535B-81F6-DF696B0BF3D3",  // 1.1792
};

// The add / download / downloaded button of a song's row (AMP.UI.Views.winmd and AMP.UI.Controls.winmd 1.1792, read
// with System.Reflection.Metadata). The row's HoverGrid sets IsHovering on it under the pointer, and only then does
// it show its marks; apple.libraryStatus = always keeps it set (win/player/library_status.cpp).
inline constexpr char kClassLibraryItemStatusButton[] = "AMP.UI.Views.LibraryItemStatusButton";
inline constexpr char kIidLibraryItemStatusButtonStatics[] = "C32482F3-ED1F-5DD2-9FF5-A1326735859F";
inline constexpr char kIidHoverGridAware[] = "5CE093A1-9FC3-5AF6-BDD1-46C6364C09A9";

namespace slot {
// AMP.Services.CommonModels.IItemStatusProvider and IActionHelperStatics.
inline constexpr int kStatusIsFavorited = 22;
inline constexpr int kStatusCanFavorite = 24;
// get_IsNowPlayingItem: the row of a list that stands for the song playing (Ampify.ui.goTo("song")).
inline constexpr int kStatusIsNowPlayingItem = 15;
// AMP.UI.Controls.IHoverGridAware and AMP.UI.Views.ILibraryItemStatusButtonStatics.
inline constexpr int kHoverGridAwareGetIsHovering = 6;
inline constexpr int kHoverGridAwarePutIsHovering = 7;
inline constexpr int kLibraryStatusButtonIsHoveringProperty = 6;
inline constexpr int kActionHelperCreateFavorite = 16;
// AMP.UI.Views.IFullScreenPlayerStatics and IFullScreenPlayer. Show takes no argument.
inline constexpr int kFullScreenPlayerStaticsInstance = 6;
inline constexpr int kFullScreenPlayerViewModel = 6;
inline constexpr int kFullScreenPlayerShow = 8;
// AMP.UI.Views.IMiniPlayerStatics and IMiniPlayer, the same shape. Show takes no argument.
inline constexpr int kMiniPlayerStaticsInstance = 6;
inline constexpr int kMiniPlayerViewModel = 6;
inline constexpr int kMiniPlayerShow = 8;
// AMP.UI.Controls.IImmersionLockup.
inline constexpr int kImmersionLockupPutAnimated = 11;

inline constexpr int kPlayerStaticsCurrent = 6;

// AMP.Services.IPlayer.
inline constexpr int kPlayerNowPlayingItem = 6;
inline constexpr int kPlayerPlayerState = 7;
// The rest of IPlayer is in kPlayerLayouts. Play, pause and the skips take no argument. The first SetPositionAsync
// overload is (TimeSpan position, Boolean scrubbing) -> IAsyncAction (winmdidl on AMP.Services.winmd 1.1792, the same
// signature in 1.1795). GetLyricsAsync(ContentDescriptor, LyricsSource) -> IAsyncOperation<LyricsInfo>: with
// StoreSyllable, the lyrics timed word by word that Apple's karaoke view shows, when the song has them (the item's own
// are often by line). Apple's lyrics pane calls GetNowPlayingLyricsAsync when it opens; until then the item has none.
// AMP.Services.CommonModels.LyricsSource: Any = 0, None = 0, UserCustom = 1, Store = 2, StoreSyllable = 3 (timed word
// by word). A value past the enum, such as 4, gets the lyrics by line, and Apple keeps them for its own pane.
inline constexpr int32_t kLyricsSourceStoreSyllable = 3;

// AMP.Services.CommonModels.IPlayerState.
inline constexpr int kStateIsPaused = 24;
inline constexpr int kStateIsPlaying = 25;

// AMP.Services.CommonModels.INowPlayingItem.
inline constexpr int kItemSubtitle = 6;
inline constexpr int kItemArtist = 7;
inline constexpr int kItemAlbum = 8;
inline constexpr int kItemArtwork = 11;
// get_ExplicitState: an AMP.Services.CommonModels.ExplicitState, None = 0, Explicit = 1, Clean = 2 (Int32).
inline constexpr int kItemExplicitState = 13;
inline constexpr int kItemName = 19;
inline constexpr int kItemIsPlaceholder = 24;
inline constexpr int kItemCurrentPosition = 30;
inline constexpr int kItemDuration = 31;
inline constexpr int kItemAudioFormat = 38;
// get_AudioFormatSampleRate and get_AudioFormatBitDepth: HSTRINGs (signature 0x0E in AMP.Services.winmd 1.1792).
inline constexpr int kItemAudioFormatSampleRate = 39;
inline constexpr int kItemAudioFormatBitDepth = 40;
// get_PlayQueueItemID and get_LyricsInfo: kNowPlayingItemLayouts.

// AMP.Services.CommonModels.IArtwork. get_BGColor writes a Windows.UI.Color (four bytes A, R, G, B) through the out
// pointer, get_Height and get_Width a double, get_Uri a Windows.Foundation.Uri.
inline constexpr int kArtworkBgColor = 6;
inline constexpr int kArtworkFormat = 10;
inline constexpr int kArtworkHeight = 12;
inline constexpr int kArtworkWidth = 14;
inline constexpr int kArtworkUri = 16;
inline constexpr int kArtworkCropCode = 17;
// Windows.Foundation.IUriRuntimeClass.
inline constexpr int kUriAbsoluteUri = 6;

// AMP.Services.CommonModels.ILyricsInfo.
inline constexpr int kLyricsHaveLyrics = 12;
inline constexpr int kLyricsStatic = 13;
inline constexpr int kLyricsTtml = 14;
inline constexpr int kLyricsLanguage = 15;

// AMP.Services.IPlayQueueStatics and IPlayQueue. DeletePlayQueueItemsAsync takes an IVector<UInt64> and returns an
// IAsyncAction.
inline constexpr int kPlayQueueStaticsCurrent = 6;
inline constexpr int kPlayQueueSections = 9;
// MovePlayQueueItemsAsync(IVector<UInt64> entries, UInt64 anchor) -> IAsyncAction, read from AMP.Services.winmd 1.1792:
// the entries go right before the anchor entry (seen on screen, 24/11/2026).
inline constexpr int kPlayQueueMove = 14;
inline constexpr int kPlayQueueDelete = 15;

// AMP.Services.IPlayQueueSection (get_SectionKind is an Int32) and, in CommonModels, IComponentModelContainer,
// IPlayQueueItem (the id is a UInt64, the duration an Int64), ITitledComponent, IContentDescriptorDriven.
inline constexpr int kSectionKind = 6;
inline constexpr int kContainerItems = 6;
inline constexpr int kQueueItemId = 6;
inline constexpr int kQueueItemSubtitle = 7;
inline constexpr int kQueueItemDuration = 10;
// CommonModels.ILockup, which PlayQueueItem implements.
inline constexpr int kLockupArtwork = 6;
// CommonModels.ISidebarItem: the character of Apple's font an entry has for icon, or its cover (a playlist).
inline constexpr int kSidebarItemIcon = 6;
inline constexpr int kSidebarItemArtwork = 28;
inline constexpr int kTitledTitle = 6;
inline constexpr int kDrivenContentDescriptor = 6;
inline constexpr int kDescriptorAdamId = 21;
// IContentDescriptor: get_AdamId is a string; the Is* getters write a Boolean (one byte).
inline constexpr int kDescriptorIsAlbum = 11;
inline constexpr int kDescriptorIsArtist = 12;
inline constexpr int kDescriptorIsComposer = 13;
inline constexpr int kDescriptorIsGenre = 14;
inline constexpr int kDescriptorIsPlaylist = 15;
inline constexpr int kDescriptorIsRadioStation = 16;
inline constexpr int kDescriptorIsContainer = 18;
inline constexpr int kDescriptorIsVideo = 19;
inline constexpr int kDescriptorIsConcert = 20;
inline constexpr int kDescriptorCanonicalId = 22;
// IContentDescriptor.MakeIdentifier: "DBID:0x...-PID:0x...-IKIND:eAlbum" for a library item, the AdamId otherwise.
inline constexpr int kDescriptorMakeIdentifier = 17;
// IContentDescriptorStatics; IActivationFactory.ActivateInstance; IStartOrQueuePlaybackArgs; IPlayer.
inline constexpr int kDescriptorsSerialize = 6;
inline constexpr int kDescriptorsDeserialize = 7;
inline constexpr int kActivateInstance = 6;
inline constexpr int kStartArgsPutAction = 7;
inline constexpr int kStartArgsPutItems = 9;
inline constexpr int kStartArgsPutStartItem = 11;
inline constexpr int kStartArgsPutShuffleMode = 17;
inline constexpr int kPlayerStartOrQueueLibraryPlayback = 8;

// AMP.UI.Controls.IScrubberControlStatics: each getter returns a DependencyProperty.
inline constexpr int kScrubberThumbVisibilityProperty = 6;
inline constexpr int kScrubberTrackHeightProperty = 7;
inline constexpr int kScrubberTrackRectRadiusProperty = 8;
}  // namespace slot

// AMP.Core.IAMPLibrary, Apple's engine seen from its window, and MediaAppExecAgentCommandAsync. The identifier is a fixed
// one, which says nothing of the layout: the kernel calls it in the family of versions whose AMP.Core.winmd was read,
// and there only.
inline constexpr char kIidLibrary[] = "F707A913-E0CE-4FD4-BCE3-425DD153285B";
inline constexpr int kLibraryExecAgentCommand = 19;
inline constexpr char kAgentCommandFamily[] = "1.1795";

// Every slot above with its interface and method, for the test against the lists of tests/data/apple/winmd/ (1.1792)
// and tests/data/apple/winmd/1.1795/: these slots are the same in both versions.
struct SlotEvidence {
    const char* interfaceName;
    const char* method;
    int slot;
};

inline constexpr SlotEvidence kSlotEvidence[] = {
    {"AMP.Services.IPlayerStatics", "get_Current", slot::kPlayerStaticsCurrent},
    {"AMP.Services.IPlayer", "get_NowPlayingItem", slot::kPlayerNowPlayingItem},
    {"AMP.Services.IPlayer", "get_PlayerState", slot::kPlayerPlayerState},
    {"AMP.Services.CommonModels.IPlayerState", "get_IsPaused", slot::kStateIsPaused},
    {"AMP.Services.CommonModels.IPlayerState", "get_IsPlaying", slot::kStateIsPlaying},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_Subtitle", slot::kItemSubtitle},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_Artist", slot::kItemArtist},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_Album", slot::kItemAlbum},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_Name", slot::kItemName},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_IsPlaceholder", slot::kItemIsPlaceholder},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_CurrentPosition", slot::kItemCurrentPosition},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_Duration", slot::kItemDuration},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_ExplicitState", slot::kItemExplicitState},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_AudioFormat", slot::kItemAudioFormat},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_AudioFormatSampleRate", slot::kItemAudioFormatSampleRate},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_AudioFormatBitDepth", slot::kItemAudioFormatBitDepth},
    {"AMP.Services.CommonModels.INowPlayingItem", "get_Artwork", slot::kItemArtwork},
    {"AMP.Services.CommonModels.IArtwork", "get_BGColor", slot::kArtworkBgColor},
    {"AMP.Services.CommonModels.IArtwork", "get_Format", slot::kArtworkFormat},
    {"AMP.Services.CommonModels.IArtwork", "get_Height", slot::kArtworkHeight},
    {"AMP.Services.CommonModels.IArtwork", "get_Width", slot::kArtworkWidth},
    {"AMP.Services.CommonModels.IArtwork", "get_Uri", slot::kArtworkUri},
    {"AMP.Services.CommonModels.IArtwork", "GetCropCode", slot::kArtworkCropCode},
    {"AMP.Services.CommonModels.ILyricsInfo", "HaveLyrics", slot::kLyricsHaveLyrics},
    {"AMP.Services.CommonModels.ILyricsInfo", "GetStaticLyrics", slot::kLyricsStatic},
    {"AMP.Services.CommonModels.ILyricsInfo", "GetTTML", slot::kLyricsTtml},
    {"AMP.Services.CommonModels.ILyricsInfo", "GetLanguage", slot::kLyricsLanguage},
    {"AMP.Services.IPlayQueueStatics", "get_Current", slot::kPlayQueueStaticsCurrent},
    {"AMP.Services.IPlayQueue", "get_Sections", slot::kPlayQueueSections},
    {"AMP.Services.IPlayQueue", "MovePlayQueueItemsAsync", slot::kPlayQueueMove},
    {"AMP.Services.IPlayQueue", "DeletePlayQueueItemsAsync", slot::kPlayQueueDelete},
    {"AMP.Services.IPlayQueueSection", "get_SectionKind", slot::kSectionKind},
    {"AMP.Services.CommonModels.IComponentModelContainer", "get_Items", slot::kContainerItems},
    {"AMP.Services.CommonModels.IPlayQueueItem", "get_PlayQueueItemID", slot::kQueueItemId},
    {"AMP.Services.CommonModels.IPlayQueueItem", "get_Subtitle", slot::kQueueItemSubtitle},
    {"AMP.Services.CommonModels.IPlayQueueItem", "get_Duration", slot::kQueueItemDuration},
    {"AMP.Services.CommonModels.ILockup", "get_Artwork", slot::kLockupArtwork},
    {"AMP.Services.CommonModels.ISidebarItem", "get_Icon", slot::kSidebarItemIcon},
    {"AMP.Services.CommonModels.ISidebarItem", "get_Artwork", slot::kSidebarItemArtwork},
    {"AMP.Services.CommonModels.ITitledComponent", "get_Title", slot::kTitledTitle},
    {"AMP.Services.CommonModels.IContentDescriptorDriven", "get_ContentDescriptor", slot::kDrivenContentDescriptor},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_AdamId", slot::kDescriptorAdamId},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_CanonicalId", slot::kDescriptorCanonicalId},
    {"AMP.Services.CommonModels.IContentDescriptor", "MakeIdentifier", slot::kDescriptorMakeIdentifier},
    {"AMP.Services.CommonModels.IContentDescriptorStatics", "SerializeContentDescriptors", slot::kDescriptorsSerialize},
    {"AMP.Services.CommonModels.IContentDescriptorStatics", "DeserializeContentDescriptors",
     slot::kDescriptorsDeserialize},
    {"AMP.Services.IStartOrQueuePlaybackArgs", "put_Action", slot::kStartArgsPutAction},
    {"AMP.Services.IStartOrQueuePlaybackArgs", "put_Items", slot::kStartArgsPutItems},
    {"AMP.Services.IStartOrQueuePlaybackArgs", "put_StartItem", slot::kStartArgsPutStartItem},
    {"AMP.Services.IStartOrQueuePlaybackArgs", "put_ShuffleMode", slot::kStartArgsPutShuffleMode},
    {"AMP.Services.IPlayer", "StartOrQueueLibraryPlaybackAsync", slot::kPlayerStartOrQueueLibraryPlayback},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsAlbum", slot::kDescriptorIsAlbum},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsArtist", slot::kDescriptorIsArtist},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsComposer", slot::kDescriptorIsComposer},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsGenre", slot::kDescriptorIsGenre},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsPlaylist", slot::kDescriptorIsPlaylist},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsRadioStation", slot::kDescriptorIsRadioStation},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsContainer", slot::kDescriptorIsContainer},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsVideo", slot::kDescriptorIsVideo},
    {"AMP.Services.CommonModels.IContentDescriptor", "get_IsConcert", slot::kDescriptorIsConcert},
    {"AMP.UI.Views.IFullScreenPlayerStatics", "Instance", slot::kFullScreenPlayerStaticsInstance},
    {"AMP.UI.Views.IFullScreenPlayer", "get_ViewModel", slot::kFullScreenPlayerViewModel},
    {"AMP.UI.Views.IFullScreenPlayer", "Show", slot::kFullScreenPlayerShow},
    {"AMP.Services.CommonModels.IItemStatusProvider", "get_IsFavorited", slot::kStatusIsFavorited},
    {"AMP.Services.CommonModels.IItemStatusProvider", "get_CanFavorite", slot::kStatusCanFavorite},
    {"AMP.Services.CommonModels.IItemStatusProvider", "get_IsNowPlayingItem", slot::kStatusIsNowPlayingItem},
    {"AMP.UI.Controls.IHoverGridAware", "get_IsHovering", slot::kHoverGridAwareGetIsHovering},
    {"AMP.UI.Controls.IHoverGridAware", "put_IsHovering", slot::kHoverGridAwarePutIsHovering},
    {"AMP.UI.Views.ILibraryItemStatusButtonStatics", "get_IsHoveringProperty",
     slot::kLibraryStatusButtonIsHoveringProperty},
    {"AMP.Services.CommonModels.IActionHelperStatics", "CreateFavoriteOrSuggestLessAction", slot::kActionHelperCreateFavorite},
    {"AMP.UI.Views.IMiniPlayerStatics", "Instance", slot::kMiniPlayerStaticsInstance},
    {"AMP.UI.Views.IMiniPlayer", "get_ViewModel", slot::kMiniPlayerViewModel},
    {"AMP.UI.Views.IMiniPlayer", "Show", slot::kMiniPlayerShow},
    {"AMP.UI.Controls.IImmersionLockup", "put_Animated", slot::kImmersionLockupPutAnimated},
    {"AMP.UI.Views.INowPlayingControl", "get_ViewModel", kNowPlayingControlViewModel},
    {"AMP.Services.CommonModels.INowPlayingViewModel", "get_GoToNowPlayingItemAction", kNowPlayingViewModelGoToItemAction},
    {"AMP.Services.CommonModels.ISidebarViewModel", "ItemInvoked", kSidebarViewModelItemInvoked},
    {"AMP.UI.Controls.IVolumeControl", "get_Level", kVolumeControlGetLevel},
    {"AMP.UI.Controls.IVolumeControl", "put_Level", kVolumeControlPutLevel},
    {"AMP.UI.Views.IArtworkImage", "get_Artwork", kArtworkImageGetArtwork},
    {"AMP.UI.Views.IArtworkImage", "put_Artwork", kArtworkImagePutArtwork},
    {"AMP.UI.Views.IArtworkImage", "get_ArtworkMaxSize", kArtworkImageGetMaxSize},
    {"AMP.UI.Views.IArtworkImage", "put_ArtworkMaxSize", kArtworkImagePutMaxSize},
    {"AMP.Services.CommonModels.IKaraokeLyricsViewModel", "get_CurrentLine", kKaraokeLyricsViewModelCurrentLine},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "get_StartTime", kKaraokeLyricsLineStartTime},
    {"AMP.Services.CommonModels.IKaraokeLyricsViewModel", "get_Lines", kKaraokeLyricsViewModelLines},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "get_Words", kKaraokeLyricsLineWords},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "get_Text", kKaraokeLyricsLineText},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "put_Text", kKaraokeLyricsLinePutText},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "get_PronunciationText", kKaraokeLyricsLinePronunciationText},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "put_PronunciationText", kKaraokeLyricsLinePutPronunciationText},
    {"AMP.Services.CommonModels.IKaraokeLyricsWord", "get_Word", kKaraokeLyricsWordGetWord},
    {"AMP.Services.CommonModels.IKaraokeLyricsWord", "put_Word", kKaraokeLyricsWordPutWord},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "get_BackgroundWords", kKaraokeLyricsLineBackgroundWords},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "get_PronunciationWords", kKaraokeLyricsLinePronunciationWords},
    {"AMP.Services.CommonModels.IKaraokeLyricsLine", "get_PronunciationBackgroundWords",
     kKaraokeLyricsLinePronunciationBackgroundWords},
    {"AMP.Services.CommonModels.IKaraokeLyricsWord", "get_IsEmphasisEligible", kKaraokeLyricsWordGetEmphasisEligible},
    {"AMP.UI.Views.IKaraokeLyricsLine", "get_Start", kKaraokeLyricsLineViewStart},
    {"AMP.UI.Controls.IScrubberControlStatics", "get_ThumbVisibilityProperty", slot::kScrubberThumbVisibilityProperty},
    {"AMP.UI.Controls.IScrubberControlStatics", "get_TrackHeightProperty", slot::kScrubberTrackHeightProperty},
    {"AMP.UI.Controls.IScrubberControlStatics", "get_TrackRectRadiusProperty", slot::kScrubberTrackRectRadiusProperty},
};

// The slots of the layouts, each with the version whose lists give it. The 1.1540 layouts have no list to check.
struct VersionedSlotEvidence {
    const char* version;
    const char* interfaceName;
    const char* method;
    int slot;
};

inline constexpr VersionedSlotEvidence kVersionedSlotEvidence[] = {
    {kAgentCommandFamily, "AMP.Core.IAMPLibrary", "MediaAppExecAgentCommandAsync", kLibraryExecAgentCommand},
    {"1.1795", "AMP.Services.IPlayer", "PlayAsync", kPlayerLayouts[0].playAsync},
    {"1.1795", "AMP.Services.IPlayer", "PauseAsync", kPlayerLayouts[0].pauseAsync},
    {"1.1795", "AMP.Services.IPlayer", "SkipPreviousAsync", kPlayerLayouts[0].skipPreviousAsync},
    {"1.1795", "AMP.Services.IPlayer", "SkipNextAsync", kPlayerLayouts[0].skipNextAsync},
    {"1.1795", "AMP.Services.IPlayer", "SetPositionAsync", kPlayerLayouts[0].setPositionAsync},
    {"1.1795", "AMP.Services.IPlayer", "GetLyricsAsync", kPlayerLayouts[0].lyricsAsync},
    {"1.1795", "AMP.Services.CommonModels.INowPlayingItem", "get_PlayQueueItemID", kNowPlayingItemLayouts[0].playQueueItemId},
    {"1.1795", "AMP.Services.CommonModels.INowPlayingItem", "get_LyricsInfo", kNowPlayingItemLayouts[0].lyricsInfo},
    {"1.1795", "AMP.UI.Views.IUIBrokerStatics", "GlobalDispatchActionAsync", kUiBrokerLayouts[0].globalDispatchAction},
    {"1.1795", "AMP.UI.Views.IUIBrokerStatics", "GetImageSource", kUiBrokerLayouts[0].getImageSource},
    {"1.1795", "AMP.UI.Views.IKaraokeLyricsView", "get_ViewModel", kKaraokeLyricsViewLayouts[0].viewModel},
    {"1.1795", "AMP.UI.Views.ISidebar", "get_ViewModel", kSidebarViewModel},
    {"1.1792", "AMP.Services.IPlayer", "PlayAsync", kPlayerLayouts[1].playAsync},
    {"1.1792", "AMP.Services.IPlayer", "PauseAsync", kPlayerLayouts[1].pauseAsync},
    {"1.1792", "AMP.Services.IPlayer", "SkipPreviousAsync", kPlayerLayouts[1].skipPreviousAsync},
    {"1.1792", "AMP.Services.IPlayer", "SkipNextAsync", kPlayerLayouts[1].skipNextAsync},
    {"1.1792", "AMP.Services.IPlayer", "SetPositionAsync", kPlayerLayouts[1].setPositionAsync},
    {"1.1792", "AMP.Services.IPlayer", "GetLyricsAsync", kPlayerLayouts[1].lyricsAsync},
    {"1.1792", "AMP.Services.CommonModels.INowPlayingItem", "get_PlayQueueItemID", kNowPlayingItemLayouts[1].playQueueItemId},
    {"1.1792", "AMP.Services.CommonModels.INowPlayingItem", "get_LyricsInfo", kNowPlayingItemLayouts[1].lyricsInfo},
    {"1.1792", "AMP.UI.Views.IUIBrokerStatics", "GlobalDispatchActionAsync", kUiBrokerLayouts[1].globalDispatchAction},
    {"1.1792", "AMP.UI.Views.IUIBrokerStatics", "GetImageSource", kUiBrokerLayouts[1].getImageSource},
    {"1.1792", "AMP.UI.Views.IKaraokeLyricsView", "get_ViewModel", kKaraokeLyricsViewLayouts[1].viewModel},
};

// AMP.Services.CommonModels.AudioFormat, in the order of its fields in AMP.Services.txt: Other, Lossless,
// HiResLossless, DolbyAtmos, Spatial, Surround. The values are taken as 0 to 5, the MIDL default for an enum without
// explicit values; the PC confirms it on a lossless and an Atmos track.
enum class AudioFormat { Other = 0, Lossless = 1, HiResLossless = 2, DolbyAtmos = 3, Spatial = 4, Surround = 5 };
// AMP.Services.CommonModels.ExplicitState, read from its constants in AMP.Services.winmd 1.1792.
enum class ExplicitState { None = 0, Explicit = 1, Clean = 2 };

}  // namespace ampify::amp
