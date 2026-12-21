#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "OpenStanceMenuCaptureLibrary.generated.h"

/**
 * Editor scripting for reviewing the menu (Python: unreal.OpenStanceMenuCaptureLibrary).
 *
 * Builds a menu screen without a viewport or a player and renders it to a PNG through the Slate widget renderer, so
 * every screen can be compared with the HTML prototype from a headless run (Tools/Unreal/capture_menu.py).
 */
UCLASS()
class UOpenStanceMenuCaptureLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Render Screen at Width x Height and write it to OutputPath as a PNG. Returns true on success.
	 *
	 * State is a semicolon list of key=value pairs that sets up what the screen shows: hub, controls_tab and
	 * options_tab (indices), category (men or women), mode (sparring or tournament), sex (male or female) and
	 * gear (0 or 1) for the fighter creator, with body (compact, medium, leantall, stocky or tall), face, skin, hairstyle, hair
	 * and eyes (indices into OpenStanceCreatedFighter's lists), righteye (the right eye's own colour), style (allrounder,
	 * counter, pressure, kicker or cutkicker), lead (left or right), guard (high, mixed, low or cross), nation (a three-letter
	 * code), creator_tab (0 Fighter, 1 Look) and preview (chung or hong: the gear's side), chung and hong with category (the nth fighter of the category on that side), versus (sides, side, pick, opponent or ready: the Versus screen's step,
	 * side meaning Select Sides with the controller already on a side), side (chung or hong, the player's side),
	 * p1, p2 and p3 (middle, chung or hong: where each controller sits on the Versus screen; mode also takes referee
	 * and spectator), ready (1, 2 or 12: locked-in picks), sample (hud, results, or
	 * career: a Career bout the created fighter won 2-0, which needs saves=), saves (sample or damaged: sample Careers in
	 * the slots, slot 1 open), tournament (8, 16 or 32: a seeded bracket in the capture's own saves, player 1 on the
	 * first men's fighter) with players (2: player 2 enters too, on the first women's fighter), progress (the number of
	 * the players' pairings they win, champion to win them all, or out to lose the first), half (0 or 1: the half of a 32
	 * bracket shown) and match (next: the next player pairing has started), dialog (pause, quit_game, quit_match or
	 * tournament, drawn over the screen; pass Screen None for the dialog alone) and focus (0 to draw no item as focused;
	 * default 1).
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	static bool CaptureScreen(EOpenStanceMenuScreen Screen, const FString& OutputPath, const FString& State, int32 Width = 1920, int32 Height = 1080);

	/**
	 * Build a fighter portrait studio (UOpenStanceFighterStudio) in the editor world, pose it Seconds into the stance and
	 * write its colour capture to OutputPath as a PNG. Returns a summary of the depth capture (min, max, share of pixels
	 * nearer than the cut-off) for checking the cut-out, or an error message.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	static FString CaptureFighterStudio(EOpenStanceBodyType BodyType, EOpenStanceSex Sex, bool bFaceLeft, float Seconds, const FString& OutputPath);

	/**
	 * As CaptureFighterStudio, for a created Career fighter (UOpenStanceFighterStudio::SetCreatedFighter) whose look is
	 * given by State's creator keys (sex, body, face, skin, hairstyle, hair, eyes, gear, preview; see CaptureScreen).
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	static FString CaptureCreatedFighter(const FString& State, bool bFaceLeft, float Seconds, const FString& OutputPath);

private:
	static FString CaptureStudio(TFunctionRef<void(class UOpenStanceFighterStudio&)> Show, bool bFaceLeft, float Seconds, const FString& OutputPath);
};
