#include "Engine/SessionEnd.h"

#include "Engine/ArmReach.h"
#include "Engine/GameApi.h"
#include "Engine/MoreEvents.h"
#include "Engine/PlayerControl.h"
#include "Engine/PlayerView.h"
#include "Engine/Question.h"
#include "Engine/Subtitles.h"

namespace SPF::Engine
{
	void EndSession()
	{
		ArmReach::Clear();
		GameApi::ForgetSession();
		MoreEvents::ForgetWeather();
		PlayerControl::ForgetKeys();
		PlayerView::LetGoAll();
		Question::Forget();
		Subtitles::Forget();
	}
}
