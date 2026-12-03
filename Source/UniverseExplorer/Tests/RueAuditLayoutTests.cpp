// Audit regression tests for the overlay's layout at every text size the settings offer (75-200 % in steps of 12.5 %), in
// 16:9, 16:10 and 4:3 windows (1080 Slate units tall at every resolution) at the 1080p and 720p DPI scales: the search
// results above the panels (F68), the inspector's action buttons (F106), the bottom bar's rows (F108), the settings panel
// (F109), the left panel's tabs and buttons (F111) and the developer overlay (F113); the UI state a text size or contrast
// change keeps (F112); and the layout rules, the ship's status line (F110) and the HUD's canvas text scale (F113).
// No game session: the overlay is built without a player controller and laid out by hand (prepass, arrange), as Slate
// does in a frame. Nothing is painted, which is the first frame of new text: text built after the overlay (search results,
// the inspector's header and rows, EVENTS rows) is given its wrapping width, so it wraps here too; text that only wraps
// automatically learns its width when painted and is checked in the rendered runs (see the audit report's runtime checks).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueUserSettings.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RuePlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/Geometry.h"
#include "Layout/SlateRect.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueHUD.h"
#include "UI/SRueMainOverlay.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

namespace
{
	/** One widget of a laid-out overlay: its geometry, its rectangle in the overlay's Slate units and its parent's index. */
	struct FRueLaidOutWidget
	{
		TSharedPtr<SWidget> Widget;
		FGeometry Geometry;
		FSlateRect Rect;
		int32 Parent = INDEX_NONE;
	};

	/** Every visible widget under Widget in paint order: a widget before its children, earlier siblings (drawn below) first. */
	void CollectLaidOut(const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, int32 Parent, float LayoutScale, TArray<FRueLaidOutWidget>& Out)
	{
		const int32 Index = Out.Num();
		const FVector2f TopLeft = FVector2f(Geometry.GetAbsolutePosition()) / LayoutScale;
		const FVector2f Size = FVector2f(Geometry.GetAbsoluteSize()) / LayoutScale;
		FRueLaidOutWidget& Entry = Out.AddDefaulted_GetRef();
		Entry.Widget = Widget;
		Entry.Geometry = Geometry;
		Entry.Rect = FSlateRect(TopLeft.X, TopLeft.Y, TopLeft.X + Size.X, TopLeft.Y + Size.Y);
		Entry.Parent = Parent;
		FArrangedChildren Children(EVisibility::Visible);
		Widget->ArrangeChildren(Geometry, Children);
		for (int32 Child = 0; Child < Children.Num(); ++Child)
		{
			CollectLaidOut(Children[Child].Widget, Children[Child].Geometry, Index, LayoutScale, Out);
		}
	}

	/**
	 * Lays the overlay out in a Width x 1080 window (Slate units) at a DPI scale, as frames do: a prepass, then the wrap boxes
	 * that follow their allotted width (the bottom bar's rows) learn it in their Tick, until the layout has settled.
	 */
	TArray<FRueLaidOutWidget> LayOutOverlay(const TSharedRef<SRueMainOverlay>& Overlay, float Width, float LayoutScale)
	{
		const FGeometry Root = FGeometry::MakeRoot(FVector2f(Width, 1080.0f), FSlateLayoutTransform(LayoutScale));
		const FName WrapBoxType(TEXT("SWrapBox"));
		TArray<FRueLaidOutWidget> Widgets;
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			Overlay->SlatePrepass(LayoutScale);
			Widgets.Reset();
			CollectLaidOut(Overlay, Root, INDEX_NONE, LayoutScale, Widgets);
			for (const FRueLaidOutWidget& Entry : Widgets)
			{
				if (Entry.Widget->GetType() == WrapBoxType)
				{
					Entry.Widget->Tick(Entry.Geometry, 0.0, 0.0f);
				}
			}
		}
		Overlay->SlatePrepass(LayoutScale);
		Widgets.Reset();
		CollectLaidOut(Overlay, Root, INDEX_NONE, LayoutScale, Widgets);
		return Widgets;
	}

	/** Index of the first laid-out widget tagged TagText, or INDEX_NONE. */
	int32 FindLaidOutTagged(const TArray<FRueLaidOutWidget>& Widgets, const TCHAR* TagText)
	{
		const FName TagName(TagText);
		return Widgets.IndexOfByPredicate([&TagName](const FRueLaidOutWidget& Entry) { return Entry.Widget->GetTag() == TagName; });
	}

	bool IsLaidOutUnder(const TArray<FRueLaidOutWidget>& Widgets, int32 Index, int32 Ancestor)
	{
		for (int32 Parent = Widgets[Index].Parent; Parent != INDEX_NONE; Parent = Widgets[Parent].Parent)
		{
			if (Parent == Ancestor)
			{
				return true;
			}
		}
		return false;
	}

	/** The buttons (SButton) laid out under the widget at Ancestor. */
	TArray<int32> LaidOutButtonsUnder(const TArray<FRueLaidOutWidget>& Widgets, int32 Ancestor)
	{
		TArray<int32> Buttons;
		const FName ButtonType(TEXT("SButton"));
		for (int32 Index = Ancestor + 1; Index < Widgets.Num(); ++Index)
		{
			if (Widgets[Index].Widget->GetType() == ButtonType && IsLaidOutUnder(Widgets, Index, Ancestor))
			{
				Buttons.Add(Index);
			}
		}
		return Buttons;
	}

	/** Slate units a laid-out edge may differ from its bound by (rounding of the DPI scale). */
	constexpr float LayoutToleranceUnits = 0.5f;
}

BEGIN_DEFINE_SPEC(FRueAuditLayoutOverlaySpec, "RUE.Audit.Layout.Overlay", RUE_UNIT_TEST_FLAGS)
	/** Every button under the widget tagged Container lies within [MinX, MaxX] (and above MaxY); returns how many there are. */
	int32 CheckButtonsWithin(const TArray<FRueLaidOutWidget>& Widgets, const TCHAR* Container, float MinX, float MaxX, float MaxY, const FString& What)
	{
		const int32 ContainerIndex = FindLaidOutTagged(Widgets, Container);
		if (!TestTrue(What + TEXT(": laid out"), ContainerIndex != INDEX_NONE))
		{
			return 0;
		}
		const TArray<int32> Buttons = LaidOutButtonsUnder(Widgets, ContainerIndex);
		for (const int32 Button : Buttons)
		{
			const FSlateRect& Rect = Widgets[Button].Rect;
			TestTrue(FString::Printf(TEXT("%s: button at x %.1f-%.1f, y %.1f-%.1f lies within x %.1f-%.1f and above y %.1f"), *What,
				Rect.Left, Rect.Right, Rect.Top, Rect.Bottom, MinX, MaxX, MaxY),
				Rect.Left >= MinX - LayoutToleranceUnits && Rect.Right <= MaxX + LayoutToleranceUnits && Rect.Bottom <= MaxY + LayoutToleranceUnits);
		}
		return Buttons.Num();
	}

	/**
	 * The text tagged Tag, built after the overlay, wraps in its first frame (nothing is painted here) and lies within
	 * [MinX, MaxX]. A wrapped line may end with a space past its slot's edge; on one line, as automatic wrapping alone would
	 * lay it out before its first paint, the texts checked here would be about twice as wide as their slot.
	 */
	void CheckWrapsInFirstFrame(const TArray<FRueLaidOutWidget>& Widgets, const TCHAR* Tag, float MinX, float MaxX, const FString& What)
	{
		const int32 Index = FindLaidOutTagged(Widgets, Tag);
		if (!TestTrue(What + TEXT(": laid out"), Index != INDEX_NONE))
		{
			return;
		}
		const FSlateRect& Rect = Widgets[Index].Rect;
		const float DesiredWidth = Widgets[Index].Widget->GetDesiredSize().X;
		TestTrue(FString::Printf(TEXT("%s: at x %.1f-%.1f within x %.1f-%.1f, and wrapped in its first frame (%.1f wide on its lines, in a slot %.1f wide)"),
			*What, Rect.Left, Rect.Right, MinX, MaxX, DesiredWidth, Rect.GetSize().X),
			Rect.Left >= MinX - LayoutToleranceUnits && Rect.Right <= MaxX + LayoutToleranceUnits && DesiredWidth <= 1.2f * Rect.GetSize().X);
	}

	/** Lays the overlay out at one text size, DPI scale and window width with every panel shown, and checks the layout. */
	void CheckLayout(float TextScale, float LayoutScale, float Width, bool bHighContrast)
	{
		const FString Where = FString::Printf(TEXT("text %.1f %%, window %.0f units wide, DPI scale %.3f"), TextScale * 100.0f, Width, LayoutScale);
		const TSharedRef<SRueMainOverlay> Overlay = SNew(SRueMainOverlay).TextScale(TextScale).HighContrast(bHighContrast);
		Overlay->ShowAllPanelsForTesting(TEXT("Barnard's Galaxy (NGC 6822)"));
		const TArray<FRueLaidOutWidget> Widgets = LayOutOverlay(Overlay, Width, LayoutScale);
		const int32 TopBar = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.TopBar"));
		const int32 LeftPanel = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.LeftPanel"));
		const int32 Inspector = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.Inspector"));
		const int32 Developer = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.DeveloperPanel"));
		const int32 BottomBar = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.BottomBar"));
		const int32 Settings = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.SettingsPanel"));
		const int32 SearchLayer = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.SearchLayer"));
		const int32 Results = FindLaidOutTagged(Widgets, TEXT("Rue.Overlay.SearchResults"));
		if (!TestTrue(Where + TEXT(": every part of the overlay is laid out"), TopBar != INDEX_NONE && LeftPanel != INDEX_NONE && Inspector != INDEX_NONE
			&& Developer != INDEX_NONE && BottomBar != INDEX_NONE && Settings != INDEX_NONE && SearchLayer != INDEX_NONE && Results != INDEX_NONE))
		{
			return;
		}
		const FSlateRect& Top = Widgets[TopBar].Rect;
		const FSlateRect& Left = Widgets[LeftPanel].Rect;
		const FSlateRect& Right = Widgets[Inspector].Rect;
		const FSlateRect& Bottom = Widgets[BottomBar].Rect;

		// Drawing order (a later widget is drawn, and takes clicks, above an earlier one where they overlap).
		TestTrue(Where + TEXT(": F68 the search results are drawn above the panels, the settings panel and the bars"),
			SearchLayer > LeftPanel && SearchLayer > Inspector && SearchLayer > Developer && SearchLayer > Settings && SearchLayer > BottomBar && SearchLayer > TopBar);
		TestTrue(Where + TEXT(": F109 the settings panel is drawn above the inspector, the OBJECTS panel and the bottom bar"),
			Settings > Inspector && Settings > LeftPanel && Settings > BottomBar);
		TestTrue(Where + TEXT(": F113 the developer overlay is drawn above the OBJECTS panel and the inspector"), Developer > LeftPanel && Developer > Inspector);

		// Places.
		const float ExpectedResultsTop = Rue::Overlay::PopupTop(Top.Bottom);
		TestTrue(FString::Printf(TEXT("%s: F68 the results start below the top bar (top bar ends at %.1f, results at %.1f)"), *Where, Top.Bottom, Widgets[Results].Rect.Top),
			Widgets[Results].Rect.Top >= Top.Bottom - LayoutToleranceUnits && FMath::IsNearlyEqual(Widgets[Results].Rect.Top, ExpectedResultsTop, LayoutToleranceUnits));
		const float ExpectedPanelsTop = Rue::Overlay::PanelTop(ExpectedResultsTop, TextScale);
		TestTrue(FString::Printf(TEXT("%s: the side panels start below the top bar and the message line (%.1f and %.1f, expected %.1f)"), *Where, Left.Top, Right.Top, ExpectedPanelsTop),
			FMath::IsNearlyEqual(Left.Top, ExpectedPanelsTop, LayoutToleranceUnits) && FMath::IsNearlyEqual(Right.Top, ExpectedPanelsTop, LayoutToleranceUnits));
		TestTrue(Where + TEXT(": the side panels end above the bottom bar"), Left.Bottom <= Bottom.Top + LayoutToleranceUnits && Right.Bottom <= Bottom.Top + LayoutToleranceUnits);
		const FSlateRect& SettingsRect = Widgets[Settings].Rect;
		TestTrue(FString::Printf(TEXT("%s: F109 the settings panel fits the window (x %.1f-%.1f, y %.1f-%.1f)"), *Where, SettingsRect.Left, SettingsRect.Right, SettingsRect.Top, SettingsRect.Bottom),
			SettingsRect.Left >= -LayoutToleranceUnits && SettingsRect.Right <= Width + LayoutToleranceUnits && SettingsRect.Top >= -LayoutToleranceUnits
			&& SettingsRect.Bottom <= 1080.0f + LayoutToleranceUnits && SettingsRect.GetSize().Y <= 660.0f + LayoutToleranceUnits);
		const FSlateRect& DeveloperRect = Widgets[Developer].Rect;
		TestTrue(FString::Printf(TEXT("%s: F113 the developer overlay lies between the OBJECTS panel and the inspector (x %.1f-%.1f)"), *Where, DeveloperRect.Left, DeveloperRect.Right),
			DeveloperRect.Left >= Left.Right - LayoutToleranceUnits && DeveloperRect.Right <= Right.Left + LayoutToleranceUnits && DeveloperRect.Top >= Top.Bottom - LayoutToleranceUnits);

		// Buttons: inside their panel, or inside the window for the bottom bar.
		const int32 Tabs = CheckButtonsWithin(Widgets, TEXT("Rue.Overlay.Tabs"), Left.Left, Left.Right, Left.Bottom, Where + TEXT(": F111 OBJECTS panel tab"));
		TestEqual(Where + TEXT(": four tabs"), Tabs, 4);
		const int32 SystemButtons = CheckButtonsWithin(Widgets, TEXT("Rue.Overlay.SystemButtons"), Left.Left, Left.Right, Left.Bottom, Where + TEXT(": F111 New system / Sol / Galaxy"));
		TestEqual(Where + TEXT(": three system buttons"), SystemButtons, 3);
		// The inspector scrolls: its buttons also stay clear of its scroll bar (8 wide with 2 on each side) inside its padding of 10.
		const int32 Actions = CheckButtonsWithin(Widgets, TEXT("Rue.Overlay.InspectorActions"), Right.Left, Right.Right - 22.0f, 1080.0f, Where + TEXT(": F106 inspector action"));
		TestEqual(Where + TEXT(": F106 Focus, Deselect, Bookmark, Show orbit, Visit system and Sol all laid out"), Actions, 6);
		const int32 BarButtons = CheckButtonsWithin(Widgets, TEXT("Rue.Overlay.BottomBar"), 10.0f, Width - 10.0f, 1080.0f, Where + TEXT(": F108 bottom bar"));
		TestEqual(Where + TEXT(": F108 the bottom bar's 19 buttons all laid out"), BarButtons, 19);

		// Text rebuilt while the game runs wraps from its first frame (a result row is new with each keystroke, the header with
		// each selection), instead of being laid out on one line, cut, for a frame.
		CheckWrapsInFirstFrame(Widgets, TEXT("Rue.Overlay.InspectorSubtitle"), Right.Left, Right.Right, Where + TEXT(": F106 inspector subtitle"));
		const FSlateRect& ResultsRect = Widgets[Results].Rect;
		CheckWrapsInFirstFrame(Widgets, TEXT("Rue.Overlay.SearchResultDetail"), ResultsRect.Left, ResultsRect.Right, Where + TEXT(": F68 search result's detail line"));

		// At 100 % text the panels keep the size and place they have always had (the video guide and the screenshots).
		if (FMath::IsNearlyEqual(TextScale, 1.0f) && FMath::IsNearlyEqual(LayoutScale, 1.0f) && FMath::IsNearlyEqual(Width, 1920.0f))
		{
			AddInfo(FString::Printf(TEXT("100 %% text, 1920 x 1080: the top bar ends at %.1f; results at %.1f, panels at %.1f"), Top.Bottom, Widgets[Results].Rect.Top, Left.Top));
			TestTrue(TEXT("100 %: the OBJECTS panel is 250 wide at x 10"), FMath::IsNearlyEqual(Left.GetSize().X, 250.0f, LayoutToleranceUnits) && FMath::IsNearlyEqual(Left.Left, 10.0f, LayoutToleranceUnits));
			TestTrue(TEXT("100 %: the inspector is 380 wide, 10 from the right"), FMath::IsNearlyEqual(Right.GetSize().X, 380.0f, LayoutToleranceUnits) && FMath::IsNearlyEqual(Right.Right, 1910.0f, LayoutToleranceUnits));
			TestTrue(TEXT("100 %: the settings panel is 620 wide, centred"), FMath::IsNearlyEqual(SettingsRect.GetSize().X, 620.0f, LayoutToleranceUnits)
				&& FMath::IsNearlyEqual(SettingsRect.Left, 650.0f, LayoutToleranceUnits));
			if (Top.Bottom + 4.0f <= 64.0f)
			{
				TestTrue(TEXT("100 %: the results start at 64 and the side panels at 92, as before"),
					FMath::IsNearlyEqual(Widgets[Results].Rect.Top, 64.0f, LayoutToleranceUnits) && FMath::IsNearlyEqual(Left.Top, 92.0f, LayoutToleranceUnits));
			}
		}
	}
END_DEFINE_SPEC(FRueAuditLayoutOverlaySpec)

void FRueAuditLayoutOverlaySpec::Define()
{
	It(TEXT("keeps every panel and button in place, inside its panel or the window, and the right panels on top, at every text size"), [this]()
	{
		if (!FSlateApplication::IsInitialized())
		{
			AddInfo(TEXT("No Slate application in this session (server or commandlet): the overlay is not laid out."));
			return;
		}
		// 16:9, 16:10 and 4:3 windows: the UI's DPI scale follows the shortest side, so every one is 1080 Slate units tall.
		const float Widths[] = { 1920.0f, 1728.0f, 1440.0f };
		// 1080p and 720p (Windows display scaling of 100-150 % gives the game window one of these sizes or one in between).
		const float LayoutScales[] = { 1.0f, 2.0f / 3.0f };
		int32 Layouts = 0;
		for (int32 Step = 0; Step <= 10; ++Step)
		{
			const float TextScale = FRueUserSettings::MinUiScale + 0.125f * static_cast<float>(Step);
			for (const float LayoutScale : LayoutScales)
			{
				for (const float Width : Widths)
				{
					CheckLayout(TextScale, LayoutScale, Width, Step % 2 == 1);
					++Layouts;
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%d layouts checked (text sizes 75-200 %%)"), Layouts));
	});
}

BEGIN_DEFINE_SPEC(FRueAuditLayoutUiStateSpec, "RUE.Audit.Layout.UiState", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditLayoutUiStateSpec)

void FRueAuditLayoutUiStateSpec::Define()
{
	It(TEXT("keeps the open tab, the search, the status line and the scroll positions across a text size or contrast change (F112)"), [this]()
	{
		if (!FSlateApplication::IsInitialized())
		{
			AddInfo(TEXT("No Slate application in this session (server or commandlet): the overlay widget is not built."));
			return;
		}
		// The overlay at 150 % text in high contrast, on the EVENTS tab with a search typed, every list scrolled, and the
		// settings panel's status line saying what "Reset all settings" just did.
		const TSharedRef<SRueMainOverlay> Before = SNew(SRueMainOverlay).TextScale(1.5f).HighContrast(true);
		FRueOverlayUiState State;
		State.LeftTab = 3;
		State.SearchText = TEXT("Mar");
		State.CaptureStatus = TEXT("All settings restored to their defaults.");
		State.ObjectsScrollOffset = 120.0f;
		State.BookmarksScrollOffset = 30.0f;
		State.LogScrollOffset = 45.0f;
		State.EventsScrollOffset = 300.0f;
		State.InspectorScrollOffset = 60.0f;
		State.SettingsScrollOffset = 240.0f;
		State.TextScale = 1.5f;
		Before->RestoreUiState(State);
		const FRueOverlayUiState Shown = Before->GetUiState();
		TestEqual(TEXT("the EVENTS tab is open"), Before->GetLeftTab(), 3);
		TestTrue(TEXT("the search text is in the box"), Shown.SearchText.Equals(TEXT("Mar"), ESearchCase::CaseSensitive));
		TestTrue(TEXT("the status line is shown"), Shown.CaptureStatus.Equals(State.CaptureStatus, ESearchCase::CaseSensitive));
		TestEqual(TEXT("the settings panel is scrolled"), Shown.SettingsScrollOffset, 240.0f);

		// What ARuePlayerController::RebuildOverlay does after Text size 100 % and High contrast off: a new overlay takes over.
		const TSharedRef<SRueMainOverlay> After = SNew(SRueMainOverlay).TextScale(1.0f).HighContrast(false);
		After->CarryOverUiState(*Before);
		const FRueOverlayUiState Kept = After->GetUiState();
		TestEqual(TEXT("the EVENTS tab stays open"), After->GetLeftTab(), 3);
		TestTrue(TEXT("the search text is kept"), Kept.SearchText.Equals(TEXT("Mar"), ESearchCase::CaseSensitive));
		TestTrue(TEXT("the 'Reset all' confirmation is kept"), Kept.CaptureStatus.Equals(TEXT("All settings restored to their defaults."), ESearchCase::CaseSensitive));
		TestTrue(TEXT("no key capture is started"), After->GetCapturingAction().IsNone());
		// Content grows about in proportion to the text, so the offsets are scaled by 1.0 / 1.5.
		TestEqual(TEXT("OBJECTS scroll position, scaled to the new text size"), Kept.ObjectsScrollOffset, 80.0f, 0.01f);
		TestEqual(TEXT("BOOKMARKS scroll position"), Kept.BookmarksScrollOffset, 20.0f, 0.01f);
		TestEqual(TEXT("LOG scroll position"), Kept.LogScrollOffset, 30.0f, 0.01f);
		TestEqual(TEXT("EVENTS scroll position (applied once its rows are built)"), Kept.EventsScrollOffset, 200.0f, 0.01f);
		TestEqual(TEXT("inspector scroll position"), Kept.InspectorScrollOffset, 40.0f, 0.01f);
		TestEqual(TEXT("settings panel scroll position"), Kept.SettingsScrollOffset, 160.0f, 0.01f);
		TestEqual(TEXT("offsets now at the new text size"), Kept.TextScale, 1.0f);

		// The default state resets an overlay in use (the runtime scenarios and the gallery clean up this way): OBJECTS, no
		// search, no status line, a key capture in progress ended without a new key, and every list back at its top.
		After->ClickKeyButton(TEXT("Land"));
		FRueOverlayUiState Clean;
		Clean.TextScale = After->GetUiState().TextScale;
		After->RestoreUiState(Clean);
		const FRueOverlayUiState Cleared = After->GetUiState();
		TestEqual(TEXT("reset: the OBJECTS tab"), After->GetLeftTab(), 0);
		TestTrue(TEXT("reset: no search, no status line"), Cleared.SearchText.IsEmpty() && Cleared.CaptureStatus.IsEmpty());
		TestTrue(TEXT("reset: the key capture has ended"), After->GetCapturingAction().IsNone());
		TestTrue(TEXT("reset: every list at its top"), Cleared.ObjectsScrollOffset == 0.0f && Cleared.BookmarksScrollOffset == 0.0f && Cleared.LogScrollOffset == 0.0f
			&& Cleared.EventsScrollOffset == 0.0f && Cleared.InspectorScrollOffset == 0.0f && Cleared.SettingsScrollOffset == 0.0f);
		// The gallery shows the end of the settings panel with an offset past it, and the next stop brings it back to the top.
		Clean.SettingsScrollOffset = 1.0e5f;
		After->RestoreUiState(Clean);
		TestTrue(TEXT("an offset past the end is kept (the view stops at the end)"), After->GetUiState().SettingsScrollOffset > 0.0f);
		Clean.SettingsScrollOffset = 0.0f;
		After->RestoreUiState(Clean);
		TestEqual(TEXT("and the next default state scrolls it back to the top"), After->GetUiState().SettingsScrollOffset, 0.0f);

		// A key capture in progress when the text size changes goes on in the new overlay (its prompt, then the key).
		Before->ClickKeyButton(TEXT("Land"));
		const TSharedRef<SRueMainOverlay> During = SNew(SRueMainOverlay).TextScale(2.0f);
		During->CarryOverUiState(*Before);
		TestTrue(TEXT("the new overlay still waits for Land's key"), During->GetCapturingAction() == FName(TEXT("Land"))
			&& During->GetCaptureStatus().StartsWith(TEXT("Press the new key for"), ESearchCase::CaseSensitive));
		During->HandleCapturedKey(EKeys::Escape);
		Before->HandleCapturedKey(EKeys::Escape);
		TestTrue(TEXT("and Escape cancels it there"), During->GetCapturingAction().IsNone()
			&& During->GetCaptureStatus().Equals(TEXT("Rebinding cancelled."), ESearchCase::CaseSensitive));
	});

	It(TEXT("opens a tab and types a search as a user does (test and gallery hooks)"), [this]()
	{
		if (!FSlateApplication::IsInitialized())
		{
			AddInfo(TEXT("No Slate application in this session (server or commandlet): the overlay widget is not built."));
			return;
		}
		const TSharedRef<SRueMainOverlay> Overlay = SNew(SRueMainOverlay);
		Overlay->SetLeftTab(2);
		TestEqual(TEXT("LOG"), Overlay->GetLeftTab(), 2);
		Overlay->SetLeftTab(7);
		TestEqual(TEXT("a tab past EVENTS opens EVENTS"), Overlay->GetLeftTab(), 3);
		Overlay->SetLeftTab(-1);
		TestEqual(TEXT("a tab before OBJECTS opens OBJECTS"), Overlay->GetLeftTab(), 0);
		Overlay->SearchFor(TEXT("Sat"));
		TestTrue(TEXT("the query is in the search box"), Overlay->GetUiState().SearchText.Equals(TEXT("Sat"), ESearchCase::CaseSensitive));
	});
}

BEGIN_DEFINE_SPEC(FRueAuditLayoutRulesSpec, "RUE.Audit.Layout.Rules", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditLayoutRulesSpec)

void FRueAuditLayoutRulesSpec::Define()
{
	It(TEXT("keeps the side panels' size up to 100 % text and widens them half as fast as the text above it"), [this]()
	{
		TestEqual(TEXT("75 %"), Rue::Overlay::SidePanelScale(0.75f), 1.0f);
		TestEqual(TEXT("100 %"), Rue::Overlay::SidePanelScale(1.0f), 1.0f);
		TestEqual(TEXT("150 %"), Rue::Overlay::SidePanelScale(1.5f), 1.25f);
		TestEqual(TEXT("200 %"), Rue::Overlay::SidePanelScale(2.0f), 1.5f);
		TestEqual(TEXT("not a number"), Rue::Overlay::SidePanelScale(static_cast<float>(Rue::Tests::NaN())), 1.0f);
	});

	It(TEXT("places the search results and the side panels as at 100 % text, and below a top bar made taller by large text"), [this]()
	{
		TestEqual(TEXT("100 % (the top bar ends near 59): results at 64, as always"), Rue::Overlay::PopupTop(58.5f), 64.0f);
		TestEqual(TEXT("100 %: side panels at 92, as always"), Rue::Overlay::PanelTop(64.0f, 1.0f), 92.0f);
		TestEqual(TEXT("75 %: side panels at 92"), Rue::Overlay::PanelTop(64.0f, 0.75f), 92.0f);
		TestEqual(TEXT("200 % (the top bar ends near 92): results just below it"), Rue::Overlay::PopupTop(92.0f), 96.0f);
		TestEqual(TEXT("200 %: side panels below the message line"), Rue::Overlay::PanelTop(96.0f, 2.0f), 152.0f);
		TestEqual(TEXT("no top bar height (not a number)"), Rue::Overlay::PopupTop(static_cast<float>(Rue::Tests::NaN())), 64.0f);
		TestEqual(TEXT("no text scale (not a number)"), Rue::Overlay::PanelTop(64.0f, static_cast<float>(Rue::Tests::NaN())), 92.0f);
	});

	It(TEXT("puts the ship's flight phase and speed before the terrain model in the top bar's line (F110)"), [this]()
	{
		const FString OverMars = Rue::Overlay::ShipStatusText(TEXT("LANDING AUTOPILOT"), TEXT("Mars"), TEXT("2,345 m"), TEXT("123.4 m/s"), true, 19724.0,
			TEXT("MGS MOLA laser altimetry"));
		TestEqualSensitive(TEXT("over a body with relief"), OverMars, FString(TEXT("Ship (assisted flight) · LANDING AUTOPILOT · near Mars · altitude 2,345 m above the terrain")
			TEXT(" · speed 123.4 m/s · ground 19724 m (MGS MOLA laser altimetry)")));
		TestTrue(TEXT("the flight phase comes first"), OverMars.Find(TEXT("LANDING AUTOPILOT")) < OverMars.Find(TEXT("near Mars")));
		TestTrue(TEXT("the speed comes before the terrain model, which an ellipsis takes first"), OverMars.Find(TEXT("speed")) < OverMars.Find(TEXT("MGS MOLA")));
		const FString InOrbit = Rue::Overlay::ShipStatusText(TEXT("flying"), TEXT("Earth"), TEXT("400.0 km"), TEXT("7.669 km/s"), false, 0.0, FString());
		TestEqualSensitive(TEXT("without relief"), InOrbit, FString(TEXT("Ship (assisted flight) · flying · near Earth · altitude 400.0 km · speed 7.669 km/s")));
	});

	It(TEXT("scales the HUD's canvas text with the text size and the UI's DPI scale, never below the text size (F113)"), [this]()
	{
		TestEqual(TEXT("1080p, 100 %"), Rue::Hud::CanvasTextScale(1.0f, 1.0f), 1.0f);
		TestEqual(TEXT("720p, 100 %: not shrunk below the engine's font"), Rue::Hud::CanvasTextScale(1.0f, 0.666f), 1.0f);
		TestEqual(TEXT("1080p, 200 %"), Rue::Hud::CanvasTextScale(2.0f, 1.0f), 2.0f);
		TestEqual(TEXT("720p, 75 %"), Rue::Hud::CanvasTextScale(0.75f, 0.666f), 0.75f);
		TestEqual(TEXT("4K, 100 %: as large next to the panels as at 1080p"), Rue::Hud::CanvasTextScale(1.0f, 2.0f), 2.0f);
		TestEqual(TEXT("4K, 150 %"), Rue::Hud::CanvasTextScale(1.5f, 2.0f), 3.0f);
		TestEqual(TEXT("not a number"), Rue::Hud::CanvasTextScale(static_cast<float>(Rue::Tests::NaN()), static_cast<float>(Rue::Tests::NaN())), 1.0f);
		TestEqual(TEXT("zero"), Rue::Hud::CanvasTextScale(0.0f, 0.0f), 1.0f);
	});
}

// F112 in the game: a text size or contrast change stored as the settings panel stores it makes the player controller build
// a new overlay (ARuePlayerController::ApplyUserSettings -> RebuildOverlay), which keeps the open tab, the search text, the
// settings panel's status line and a key capture in progress. A forced apply (the start of every runtime scenario) builds a
// fresh overlay, so no scenario inherits another's tab, search or status line.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditLayoutScenarioTest, "RUE.Runtime.AuditLayoutScenario", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueAuditLayoutScenarioTest::RunTest(const FString& Parameters)
{
	UWorld* World = Rue::Tests::RuntimeScenarioWorld();
	ARuePlayerController* Controller = World ? Cast<ARuePlayerController>(World->GetFirstPlayerController()) : nullptr;
	URueUserSettingsSubsystem* Settings = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("game world with the player controller"), Controller) || !TestNotNull(TEXT("user settings"), Settings))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("auditlayout"))))
	{
		return false;
	}
	const bool bPanelWasOpen = Controller->IsSettingsPanelVisible();
	const TSharedPtr<SRueMainOverlay> Before = Controller->GetOverlayWidget();
	if (TestTrue(TEXT("overlay"), Before.IsValid()))
	{
		// What the user left on the overlay: the EVENTS tab, a search typed, the confirmation of "Reset all settings".
		Before->SetLeftTab(3);
		FRueOverlayUiState Left = Before->GetUiState();
		Left.SearchText = TEXT("Mar");
		Left.CaptureStatus = TEXT("All settings restored to their defaults.");
		Before->RestoreUiState(Left);

		// Text size 150 % and high contrast, stored as the settings panel stores them.
		FRueUserSettings Changed = Settings->Get();
		Changed.UiScale = 1.5f;
		Changed.bHighContrast = true;
		Settings->Set(Changed);
		Controller->ApplyUserSettings();
		const TSharedPtr<SRueMainOverlay> After = Controller->GetOverlayWidget();
		if (TestTrue(TEXT("a new overlay is built for the new text size and contrast"), After.IsValid() && After != Before))
		{
			const FRueOverlayUiState Kept = After->GetUiState();
			TestEqual(TEXT("the EVENTS tab stays open"), After->GetLeftTab(), 3);
			TestTrue(TEXT("the search text is kept"), Kept.SearchText.Equals(TEXT("Mar"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("the 'Reset all' confirmation is kept"), Kept.CaptureStatus.Equals(TEXT("All settings restored to their defaults."), ESearchCase::CaseSensitive));

			// A key capture in progress (the settings panel open) goes on in the overlay built for the next text size.
			if (!Controller->IsSettingsPanelVisible())
			{
				Controller->ToggleSettingsPanel();
			}
			After->ClickKeyButton(TEXT("Land"));
			Changed.UiScale = 2.0f;
			Settings->Set(Changed);
			Controller->ApplyUserSettings();
			const TSharedPtr<SRueMainOverlay> During = Controller->GetOverlayWidget();
			TestTrue(TEXT("the key capture goes on in the next overlay"), During.IsValid() && During != After && During->GetCapturingAction() == FName(TEXT("Land")));
			if (During.IsValid())
			{
				During->HandleCapturedKey(EKeys::Escape);
				TestTrue(TEXT("and Escape cancels it there, Land keeping its key"), During->GetCapturingAction().IsNone() && Controller->IsKeyMapped(TEXT("Land"), FRueUserSettings::DefaultKey(TEXT("Land"))));
			}
		}

		// A forced apply builds a fresh overlay: nothing of the EVENTS tab, the search or the status line is carried over.
		const TSharedPtr<SRueMainOverlay> BeforeForced = Controller->GetOverlayWidget();
		Controller->ApplyUserSettings(true);
		const TSharedPtr<SRueMainOverlay> Fresh = Controller->GetOverlayWidget();
		TestTrue(TEXT("a forced apply builds a fresh overlay (OBJECTS, no search, no status line, no key capture)"), Fresh.IsValid() && Fresh != BeforeForced
			&& Fresh->GetLeftTab() == 0 && Fresh->GetUiState().SearchText.IsEmpty() && Fresh->GetCaptureStatus().IsEmpty() && Fresh->GetCapturingAction().IsNone());
	}
	// Clean-up, also after a failed check: the defaults (100 % text, normal contrast), a clean overlay (OBJECTS, no search, no
	// status line, no key capture, every list at its top) and the settings panel as it was. Then the scratch file goes.
	Rue::Tests::ResetToScratchDefaults(*Settings, Settings->Get().DisplayMode);
	Controller->ApplyUserSettings();
	if (const TSharedPtr<SRueMainOverlay> Last = Controller->GetOverlayWidget())
	{
		FRueOverlayUiState Clean;
		Clean.TextScale = Last->GetUiState().TextScale;
		Last->RestoreUiState(Clean);
	}
	if (Controller->IsSettingsPanelVisible() != bPanelWasOpen)
	{
		Controller->ToggleSettingsPanel();
	}
	Rue::Tests::EndRuntimeScenario(TEXT("auditlayout"));
	return true;
}

#endif
