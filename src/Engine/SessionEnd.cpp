#include "Engine/SessionEnd.h"

#include "Engine/ArmReach.h"
#include "Engine/BodyDrag.h"
#include "Engine/GameApi.h"
#include "Engine/Highlight.h"
#include "Engine/MoreEvents.h"
#include "Engine/PlayerControl.h"
#include "Engine/PlayerView.h"
#include "Engine/Question.h"
#include "Engine/QuietNpcs.h"
#include "Engine/Speech.h"
#include "Engine/Subtitles.h"

namespace SPF::Engine
{
	void EndSession()
	{
		ArmReach::Clear();
		BodyDrag::Clear();
		GameApi::ForgetSession();
		Highlight::Forget();
		MoreEvents::ForgetWeather();
		PlayerControl::ForgetKeys();
		PlayerView::LetGoAll();
		Question::Forget();
		QuietNpcs::EndNow();
		Speech::Silence();
		Subtitles::Forget();
	}
}
