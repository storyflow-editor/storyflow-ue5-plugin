// Copyright 2026 StoryFlow. All Rights Reserved.
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "UI/Templates/StoryFlowWheelLayout.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

/**
 * The dialogue wheel's geometry against the golden StoryFlow Editor writes from its runtime-layout.js
 * (TestContent/wheel-golden.json, the editor's tests/ui-parity/wheel-golden.json copied as it is). Every value of
 * FStoryFlowWheelLayout is written in the golden's shape and compared with the golden's: numbers within Tolerance,
 * strings and unset values exactly and colours per channel within half a step of 255. A shade's stop offsets are
 * compared as the percents the runtime writes. The golden gives the arrow's slide as a percent of its box, which is
 * compared in du through that box. A section or key the golden gains fails here until this test compares it.
 */
namespace StoryFlowWheelLayoutTests
{
	using FLayout = FStoryFlowWheelLayout;

	/** The runtime rounds to a thousandth */
	constexpr double Tolerance = 0.0011;
	constexpr double ColorTolerance = 0.5 / 255;

	/** The golden as one value, or null when it can't be read */
	TSharedPtr<FJsonValue> ReadGolden()
	{
		const FString Path = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("StoryFlowPlugin"))->GetBaseDir(), TEXT("TestContent/wheel-golden.json"));
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json.IsValid())
		{
			return nullptr;
		}
		return MakeShared<FJsonValueObject>(Json);
	}

	bool IsType(const TSharedPtr<FJsonValue>& Value, const EJson Type)
	{
		return Value.IsValid() && Value->Type == Type;
	}

	/** The field Key of the golden's object Value, or null where it has none */
	TSharedPtr<FJsonValue> FieldOf(const TSharedPtr<FJsonValue>& Value, const FString& Key)
	{
		return IsType(Value, EJson::Object) ? Value->AsObject()->TryGetField(Key) : nullptr;
	}

	/** The items of the golden's array Value, none where it is not an array */
	TArray<TSharedPtr<FJsonValue>> ItemsOf(const TSharedPtr<FJsonValue>& Value)
	{
		return IsType(Value, EJson::Array) ? Value->AsArray() : TArray<TSharedPtr<FJsonValue>>();
	}

	/** The item Index of the golden's array Value, or null where it has none */
	TSharedPtr<FJsonValue> ItemOf(const TSharedPtr<FJsonValue>& Value, const int32 Index)
	{
		const TArray<TSharedPtr<FJsonValue>> Items = ItemsOf(Value);
		return Items.IsValidIndex(Index) ? Items[Index] : nullptr;
	}

	/** An object's keys in one order, compared case-sensitively as JavaScript compares them; none for another value */
	TArray<FString> SortedKeys(const TSharedPtr<FJsonValue>& Value)
	{
		TArray<FString> Keys;
		if (IsType(Value, EJson::Object))
		{
			// Through the pairs, as the importer reads them, so the key type of any engine version converts
			for (const auto& Pair : Value->AsObject()->Values)
			{
				Keys.Add(FString(*Pair.Key));
			}
		}
		Keys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		return Keys;
	}

	bool SameKeys(const TArray<FString>& A, const TArray<FString>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); Index++)
		{
			if (!A[Index].Equals(B[Index], ESearchCase::CaseSensitive))
			{
				return false;
			}
		}
		return true;
	}

	/** A value as text, for a difference's message */
	FString Show(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid())
		{
			return TEXT("nothing");
		}
		switch (Value->Type)
		{
		case EJson::Number:
			return FString::Printf(TEXT("%.12g"), Value->AsNumber());
		case EJson::String:
			return TEXT("\"") + Value->AsString() + TEXT("\"");
		case EJson::Boolean:
			return Value->AsBool() ? TEXT("true") : TEXT("false");
		case EJson::Array:
		{
			TArray<FString> Items;
			for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
			{
				Items.Add(Show(Item));
			}
			return TEXT("[") + FString::Join(Items, TEXT(", ")) + TEXT("]");
		}
		case EJson::Object:
		{
			TArray<FString> Fields;
			for (const FString& Key : SortedKeys(Value))
			{
				Fields.Add(Key + TEXT(": ") + Show(Value->AsObject()->TryGetField(Key)));
			}
			return TEXT("{") + FString::Join(Fields, TEXT(", ")) + TEXT("}");
		}
		default:
			return TEXT("null");
		}
	}

	/** Strings case-sensitively, booleans by value and nulls as nulls */
	bool SameValue(const TSharedPtr<FJsonValue>& Actual, const TSharedPtr<FJsonValue>& Expected)
	{
		if (!Actual.IsValid() || Actual->Type != Expected->Type)
		{
			return false;
		}
		switch (Expected->Type)
		{
		case EJson::String:
			return Actual->AsString().Equals(Expected->AsString(), ESearchCase::CaseSensitive);
		case EJson::Boolean:
			return Actual->AsBool() == Expected->AsBool();
		default:
			return true;
		}
	}

	/** A colour's channels from 0 to 1 */
	struct FChannels
	{
		double R = 0, G = 0, B = 0, A = 0;
	};

	FChannels ChannelsOf(const FColor& Color)
	{
		return {Color.R / 255.0, Color.G / 255.0, Color.B / 255.0, Color.A / 255.0};
	}

	/** A fill the runtime reads as a colour: # and 6 or 8 hex digits */
	bool IsHex(const FString& Fill)
	{
		if ((Fill.Len() != 7 && Fill.Len() != 9) || Fill[0] != TEXT('#'))
		{
			return false;
		}
		for (int32 Index = 1; Index < Fill.Len(); Index++)
		{
			if (!FChar::IsHexDigit(Fill[Index]))
			{
				return false;
			}
		}
		return true;
	}

	/** What one test compared and every difference it found, reported together when the test ends */
	struct FGoldenCheck
	{
		TArray<FString> Failures;
		int32 Compared = 0;

		/**
		 * Compares a value of the layout, written in the golden's shape, with the golden's: objects by their keys, arrays
		 * item by item, numbers within Tolerance and the rest, strings and nulls, exactly.
		 */
		void Compare(const FString& Label, const TSharedPtr<FJsonValue>& Actual, const TSharedPtr<FJsonValue>& Expected)
		{
			if (!Expected.IsValid())
			{
				Differs(Label, Show(Actual), TEXT("nothing"));
				return;
			}
			switch (Expected->Type)
			{
			case EJson::Object:
			{
				const TArray<FString> GoldenKeys = SortedKeys(Expected);
				const TArray<FString> ActualKeys = SortedKeys(Actual);
				if (!IsType(Actual, EJson::Object) || !SameKeys(ActualKeys, GoldenKeys))
				{
					Differs(Label + TEXT(": keys"), IsType(Actual, EJson::Object) ? FString::Join(ActualKeys, TEXT(", ")) : Show(Actual), FString::Join(GoldenKeys, TEXT(", ")));
					return;
				}
				for (const FString& Key : GoldenKeys)
				{
					Compare(Label + TEXT(".") + Key, Actual->AsObject()->TryGetField(Key), Expected->AsObject()->TryGetField(Key));
				}
				return;
			}
			case EJson::Array:
			{
				const TArray<TSharedPtr<FJsonValue>>& Items = Expected->AsArray();
				if (!IsType(Actual, EJson::Array) || Actual->AsArray().Num() != Items.Num())
				{
					Differs(Label + TEXT(": items"), Show(Actual), Show(Expected));
					return;
				}
				for (int32 Index = 0; Index < Items.Num(); Index++)
				{
					Compare(FString::Printf(TEXT("%s[%d]"), *Label, Index), Actual->AsArray()[Index], Items[Index]);
				}
				return;
			}
			case EJson::Number:
				if (IsType(Actual, EJson::Number))
				{
					Number(Label, Actual->AsNumber(), Expected->AsNumber(), Tolerance);
				}
				else
				{
					Differs(Label, Show(Actual), Show(Expected));
				}
				return;
			default:
				Compared++;
				if (!SameValue(Actual, Expected))
				{
					Differs(Label, Show(Actual), Show(Expected));
				}
				return;
			}
		}

		/** Holds the golden's object to these keys, so a key it gains fails until the test compares it */
		void HoldKeys(const FString& Label, const TSharedPtr<FJsonValue>& Expected, TArray<FString> Held)
		{
			Compared++;
			Held.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
			const TArray<FString> GoldenKeys = SortedKeys(Expected);
			if (!IsType(Expected, EJson::Object) || !SameKeys(Held, GoldenKeys))
			{
				Differs(Label + TEXT(": keys"), FString::Join(Held, TEXT(", ")), IsType(Expected, EJson::Object) ? FString::Join(GoldenKeys, TEXT(", ")) : Show(Expected));
			}
		}

		/** Compares two colours channel by channel within ColorTolerance */
		void SameColor(const FString& Label, const FColor& Actual, const FChannels& Expected)
		{
			const FChannels Channels = ChannelsOf(Actual);
			Number(Label + TEXT(".r"), Channels.R, Expected.R, ColorTolerance);
			Number(Label + TEXT(".g"), Channels.G, Expected.G, ColorTolerance);
			Number(Label + TEXT(".b"), Channels.B, Expected.B, ColorTolerance);
			Number(Label + TEXT(".a"), Channels.A, Expected.A, ColorTolerance);
		}

		/** The number the golden gives at Value, an input of the test, or 0 with a failure where it gives none */
		double NumberAt(const FString& Label, const TSharedPtr<FJsonValue>& Value)
		{
			if (IsType(Value, EJson::Number))
			{
				return Value->AsNumber();
			}
			Failures.Add(Label + TEXT(": the golden gives no number here"));
			return 0;
		}

		/** The text the golden gives at Value, an input of the test, or nothing with a failure where it gives none */
		FString StringAt(const FString& Label, const TSharedPtr<FJsonValue>& Value)
		{
			if (IsType(Value, EJson::String))
			{
				return Value->AsString();
			}
			Failures.Add(Label + TEXT(": the golden gives no text here"));
			return FString();
		}

		/** The golden's [r, g, b, alpha], the channels from 0 to 255 and the alpha from 0 to 1 */
		FChannels RgbaAt(const FString& Label, const TSharedPtr<FJsonValue>& Value)
		{
			if (ItemsOf(Value).Num() != 4)
			{
				Failures.Add(Label + TEXT(": the golden gives no [r, g, b, alpha] here"));
				return FChannels();
			}
			return {NumberAt(Label, ItemOf(Value, 0)) / 255, NumberAt(Label, ItemOf(Value, 1)) / 255, NumberAt(Label, ItemOf(Value, 2)) / 255, NumberAt(Label, ItemOf(Value, 3))};
		}

		/** Fails the test with every difference found. A test that compared nothing fails too. */
		void Pass(FAutomationTestBase& Test) const
		{
			Test.AddInfo(FString::Printf(TEXT("%d values compared"), Compared));
			for (int32 Index = 0; Index < FMath::Min(Failures.Num(), 40); Index++)
			{
				Test.AddError(Failures[Index]);
			}
			if (Failures.Num() > 0)
			{
				Test.AddError(FString::Printf(TEXT("%d of %d values differ from the golden"), Failures.Num(), Compared));
			}
			Test.TestTrue(TEXT("the test compared something"), Compared > 0);
		}

	private:
		void Number(const FString& Label, const double Actual, const double Expected, const double Within)
		{
			Compared++;
			if (!(FMath::Abs(Actual - Expected) <= Within))
			{
				Differs(Label, FString::Printf(TEXT("%.12g"), Actual), FString::Printf(TEXT("%.12g"), Expected));
			}
		}

		void Differs(const FString& Label, const FString& Actual, const FString& Expected)
		{
			Failures.Add(FString::Printf(TEXT("%s: got %s, expected %s"), *Label, *Actual, *Expected));
		}
	};

	TSharedPtr<FJsonValue> NumberJson(const double Value)
	{
		return MakeShared<FJsonValueNumber>(Value);
	}

	TSharedPtr<FJsonValue> StringJson(const FString& Value)
	{
		return MakeShared<FJsonValueString>(Value);
	}

	TSharedPtr<FJsonValue> NullJson()
	{
		return MakeShared<FJsonValueNull>();
	}

	TSharedPtr<FJsonValue> ArrayJson(const TArray<TSharedPtr<FJsonValue>>& Items)
	{
		return MakeShared<FJsonValueArray>(Items);
	}

	/** An object in the golden's shape, built field by field */
	struct FObjectJson
	{
		TSharedRef<FJsonObject> Fields = MakeShared<FJsonObject>();

		FObjectJson& With(const FString& Key, const TSharedPtr<FJsonValue>& Value)
		{
			Fields->SetField(Key, Value);
			return *this;
		}

		TSharedPtr<FJsonValue> Json() const
		{
			return MakeShared<FJsonValueObject>(Fields);
		}
	};

	TSharedPtr<FJsonValue> RectJson(const FStoryFlowWheelRect& Rect)
	{
		return ArrayJson({NumberJson(Rect.X), NumberJson(Rect.Y), NumberJson(Rect.W), NumberJson(Rect.H)});
	}

	TSharedPtr<FJsonValue> VectorJson(const FVector2D& Vector)
	{
		return ArrayJson({NumberJson(Vector.X), NumberJson(Vector.Y)});
	}

	TSharedPtr<FJsonValue> PointsJson(const TArray<FVector2D>& Points)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		for (const FVector2D& Point : Points)
		{
			Items.Add(VectorJson(Point));
		}
		return ArrayJson(Items);
	}

	TSharedPtr<FJsonValue> ShapeJson(const FStoryFlowWheelShape& Shape)
	{
		return FObjectJson().With(TEXT("box"), RectJson(Shape.Box)).With(TEXT("points"), PointsJson(Shape.Points)).Json();
	}

	TSharedPtr<FJsonValue> SlotJson(const FStoryFlowWheelSlot& Slot)
	{
		return FObjectJson()
			.With(TEXT("box"), RectJson(Slot.Box))
			.With(TEXT("points"), PointsJson(Slot.Points))
			.With(TEXT("label"), FObjectJson()
				.With(TEXT("x"), NumberJson(Slot.Label.X))
				.With(TEXT("y"), NumberJson(Slot.Label.Y))
				.With(TEXT("width"), NumberJson(Slot.Label.Width))
				.With(TEXT("align"), StringJson(Slot.Label.Align))
				.Json())
			.With(TEXT("leader"), ShapeJson(Slot.Leader))
			.With(TEXT("edge"), ShapeJson(Slot.Edge))
			.With(TEXT("hubHit"), ShapeJson(Slot.HubHit))
			.With(TEXT("leaderHit"), ShapeJson(Slot.LeaderHit))
			.Json();
	}

	/** A stop's offset runs from 0 to 1 here and is a percent in the golden */
	TSharedPtr<FJsonValue> GradientJson(const FStoryFlowWheelGradient& Gradient)
	{
		TArray<TSharedPtr<FJsonValue>> Stops;
		for (const FStoryFlowWheelStop& Stop : Gradient.Stops)
		{
			Stops.Add(ArrayJson({NumberJson(Stop.Offset * 100), NumberJson(Stop.Alpha)}));
		}
		return FObjectJson()
			.With(TEXT("radii"), VectorJson(Gradient.Radii))
			.With(TEXT("at"), VectorJson(Gradient.At))
			.With(TEXT("stops"), ArrayJson(Stops))
			.Json();
	}

	TSharedPtr<FJsonValue> ShadeJson(const FStoryFlowWheelShade& Shade)
	{
		return FObjectJson().With(TEXT("dark"), GradientJson(Shade.Dark)).With(TEXT("light"), GradientJson(Shade.Light)).Json();
	}

	/** Everything the layout gives for one wheel, in the shape of one of the golden's cases */
	TSharedPtr<FJsonValue> CaseJson(const FStoryFlowWheelGeometry& G)
	{
		FObjectJson Slots, Stretches, Shade;
		for (const TPair<FString, FStoryFlowWheelSlot>& Slot : G.Slots)
		{
			Slots.With(Slot.Key, SlotJson(Slot.Value));
			Shade.With(Slot.Key, ShadeJson(FLayout::Shade(G, Slot.Value.Box)));
		}
		for (const TPair<FString, FStoryFlowWheelShape>& Stretch : G.Stretches)
		{
			Stretches.With(Stretch.Key, ShapeJson(Stretch.Value));
			Shade.With(TEXT("stretch-") + Stretch.Key, ShadeJson(FLayout::Shade(G, Stretch.Value.Box)));
		}
		return FObjectJson()
			.With(TEXT("geometry"), FObjectJson()
				.With(TEXT("cx"), NumberJson(G.Cx))
				.With(TEXT("cy"), NumberJson(G.Cy))
				.With(TEXT("hy"), NumberJson(G.Hy))
				.With(TEXT("outer"), NumberJson(G.Outer))
				.With(TEXT("inner"), NumberJson(G.Inner))
				.With(TEXT("slots"), Slots.Json())
				.With(TEXT("stretches"), Stretches.Json())
				.Json())
			.With(TEXT("back"), FObjectJson()
				.With(TEXT("box"), RectJson(FLayout::BackRect(G)))
				.With(TEXT("edge"), NumberJson(FLayout::FWheel::FEdge::Width))
				.Json())
			.With(TEXT("hub"), RectJson(FLayout::HubRect(G)))
			.With(TEXT("rims"), FObjectJson()
				.With(TEXT("outer"), RectJson(FLayout::RimRect(G, true)))
				.With(TEXT("inner"), RectJson(FLayout::RimRect(G, false)))
				.Json())
			.With(TEXT("pointer"), FObjectJson()
				.With(TEXT("box"), RectJson(FLayout::PointerBox(G)))
				.With(TEXT("points"), PointsJson(FLayout::PointerPoints(G)))
				.With(TEXT("out"), NumberJson(FLayout::PointerOut(G)))
				.With(TEXT("circle"), RectJson(FLayout::PointerCircleRect(G)))
				.Json())
			.With(TEXT("shade"), Shade.Json())
			.Json();
	}

	/**
	 * A case of the golden as the layout gives it: without its size and gap, which are the layout's input, and with its
	 * pointer's outPercent as out. The runtime writes the arrow's slide as a percent of its box (translateX) and
	 * PointerOut gives du.
	 */
	TSharedPtr<FJsonValue> ExpectedCase(FGoldenCheck& Check, const FString& Label, const TSharedPtr<FJsonValue>& Case)
	{
		if (!IsType(Case, EJson::Object))
		{
			return Case;
		}
		const TSharedRef<FJsonObject> Expected = MakeShared<FJsonObject>(*Case->AsObject());
		Expected->RemoveField(TEXT("size"));
		Expected->RemoveField(TEXT("gap"));
		const TSharedPtr<FJsonValue> Pointer = FieldOf(Case, TEXT("pointer"));
		if (IsType(Pointer, EJson::Object))
		{
			const TSharedRef<FJsonObject> InDu = MakeShared<FJsonObject>(*Pointer->AsObject());
			const double OutPercent = Check.NumberAt(Label + TEXT(".pointer.outPercent"), FieldOf(Pointer, TEXT("outPercent")));
			const double BoxWidth = Check.NumberAt(Label + TEXT(".pointer.box[2]"), ItemOf(FieldOf(Pointer, TEXT("box")), 2));
			InDu->SetNumberField(TEXT("out"), OutPercent / 100 * BoxWidth);
			InDu->RemoveField(TEXT("outPercent"));
			Expected->SetField(TEXT("pointer"), MakeShared<FJsonValueObject>(InDu));
		}
		return MakeShared<FJsonValueObject>(Expected);
	}

	/** WHEEL as the layout holds it, by the golden's names */
	TSharedPtr<FJsonValue> WheelJson()
	{
		using FWheel = FLayout::FWheel;
		return FObjectJson()
			.With(TEXT("OUTER"), NumberJson(FWheel::Outer))
			.With(TEXT("OUTER_W"), NumberJson(FWheel::OuterW))
			.With(TEXT("INNER"), NumberJson(FWheel::Inner))
			.With(TEXT("TILT"), NumberJson(FWheel::Tilt))
			.With(TEXT("RISE"), NumberJson(FWheel::Rise))
			.With(TEXT("GAP_DEG"), NumberJson(FWheel::GapDeg))
			.With(TEXT("ARC_POINTS"), NumberJson(FWheel::ArcPoints))
			.With(TEXT("RIM"), NumberJson(FWheel::Rim))
			.With(TEXT("WIDTH"), NumberJson(FWheel::Width))
			.With(TEXT("HEIGHT"), NumberJson(FWheel::Height))
			.With(TEXT("LEADER"), FObjectJson()
				.With(TEXT("WIDTH"), NumberJson(FWheel::FLeader::Width))
				.With(TEXT("GAP"), NumberJson(FWheel::FLeader::Gap))
				.With(TEXT("REACH"), NumberJson(FWheel::FLeader::Reach))
				.With(TEXT("TAIL"), NumberJson(FWheel::FLeader::Tail))
				.With(TEXT("HIT"), NumberJson(FWheel::FLeader::Hit))
				.Json())
			.With(TEXT("HUB"), FObjectJson()
				.With(TEXT("COLOR"), StringJson(FWheel::FHub::Color))
				.With(TEXT("FAR"), NumberJson(FWheel::FHub::Far))
				.With(TEXT("NEAR"), NumberJson(FWheel::FHub::Near))
				.Json())
			.With(TEXT("SHADE"), FObjectJson()
				.With(TEXT("LIGHT"), NumberJson(FWheel::FShade::Light))
				.With(TEXT("LIGHT_FROM"), NumberJson(FWheel::FShade::LightFrom))
				.With(TEXT("DARK"), NumberJson(FWheel::FShade::Dark))
				.With(TEXT("DARK_TO"), NumberJson(FWheel::FShade::DarkTo))
				.Json())
			.With(TEXT("BACK"), FObjectJson()
				.With(TEXT("ALPHA"), NumberJson(FWheel::FBack::Alpha))
				.Json())
			.With(TEXT("EDGE"), FObjectJson()
				.With(TEXT("WIDTH"), NumberJson(FWheel::FEdge::Width))
				.With(TEXT("ALPHA"), NumberJson(FWheel::FEdge::Alpha))
				.Json())
			.Json();
	}

	/** WHEEL_POINTER as the layout holds it, by the golden's names */
	TSharedPtr<FJsonValue> WheelPointerJson()
	{
		using FWheelPointer = FLayout::FWheelPointer;
		TArray<TSharedPtr<FJsonValue>> Points;
		for (const auto& Point : FWheelPointer::Points)
		{
			Points.Add(ArrayJson({NumberJson(Point[0]), NumberJson(Point[1])}));
		}
		return FObjectJson()
			.With(TEXT("POINTS"), ArrayJson(Points))
			.With(TEXT("BOX"), NumberJson(FWheelPointer::Box))
			.With(TEXT("OUT"), NumberJson(FWheelPointer::Out))
			.With(TEXT("IN_SCALE"), NumberJson(FWheelPointer::InScale))
			.With(TEXT("CIRCLE"), NumberJson(FWheelPointer::Circle))
			.With(TEXT("REST_OPACITY"), NumberJson(FWheelPointer::RestOpacity))
			.With(TEXT("TURN_MS"), NumberJson(FWheelPointer::TurnMs))
			.With(TEXT("REST_DELAY_MS"), NumberJson(FWheelPointer::RestDelayMs))
			.Json();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutGoldenTest, "StoryFlow.Templates.WheelLayout.GoldenHoldsOnlyWhatThisTestCompares", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutGoldenTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	FGoldenCheck Check;
	Check.HoldKeys(TEXT("the golden"), Golden, {TEXT("source"), TEXT("WHEEL"), TEXT("WHEEL_POINTER"), TEXT("slots"), TEXT("angles"), TEXT("turns"), TEXT("leaderColors"), TEXT("hubFills"), TEXT("dark"), TEXT("cases")});
	Check.Compare(TEXT("source"), StringJson(TEXT("src/renderer/runtime/runtime-layout.js")), FieldOf(Golden, TEXT("source")));
	TestTrue(TEXT("the golden has cases"), ItemsOf(FieldOf(Golden, TEXT("cases"))).Num() > 0);
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutConstantsTest, "StoryFlow.Templates.WheelLayout.ConstantsAreTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutConstantsTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	FGoldenCheck Check;
	Check.Compare(TEXT("WHEEL"), WheelJson(), FieldOf(Golden, TEXT("WHEEL")));
	Check.Compare(TEXT("WHEEL_POINTER"), WheelPointerJson(), FieldOf(Golden, TEXT("WHEEL_POINTER")));
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutSlotsTest, "StoryFlow.Templates.WheelLayout.SlotsAreTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutSlotsTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	FGoldenCheck Check;
	const TSharedPtr<FJsonValue> Counts = FieldOf(Golden, TEXT("slots"));
	for (const FString& Count : SortedKeys(Counts))
	{
		const TOptional<TArray<FString>> Taken = FLayout::Slots(FCString::Atoi(*Count));
		TArray<TSharedPtr<FJsonValue>> Names;
		if (Taken.IsSet())
		{
			for (const FString& Name : Taken.GetValue())
			{
				Names.Add(StringJson(Name));
			}
		}
		Check.Compare(FString::Printf(TEXT("Slots(%s)"), *Count), Taken.IsSet() ? ArrayJson(Names) : NullJson(), FieldOf(Counts, Count));
	}
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutSlotAnglesTest, "StoryFlow.Templates.WheelLayout.SlotAnglesAreTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutSlotAnglesTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	FGoldenCheck Check;
	const TSharedPtr<FJsonValue> Angles = FieldOf(Golden, TEXT("angles"));
	for (const FString& Slot : SortedKeys(Angles))
	{
		Check.Compare(FString::Printf(TEXT("SlotAngle(%s)"), *Slot), NumberJson(FLayout::SlotAngle(Slot)), FieldOf(Angles, Slot));
	}
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutPointerTurnsTest, "StoryFlow.Templates.WheelLayout.PointerTurnsAreTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutPointerTurnsTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	FGoldenCheck Check;
	for (const TSharedPtr<FJsonValue>& Turn : ItemsOf(FieldOf(Golden, TEXT("turns"))))
	{
		const double From = Check.NumberAt(TEXT("a turn's from"), ItemOf(Turn, 0));
		const double To = Check.NumberAt(TEXT("a turn's to"), ItemOf(Turn, 1));
		Check.Compare(FString::Printf(TEXT("PointerTurn(%g, %g)"), From, To), NumberJson(FLayout::PointerTurn(From, To)), ItemOf(Turn, 2));
	}
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutLeaderColorsTest, "StoryFlow.Templates.WheelLayout.LeaderColorsAreTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutLeaderColorsTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	// The runtime keeps a fill that isn't a hex colour (the golden's transparent) as it is given. A fill here is always
	// an FColor, so such a fill has no input here and is skipped.
	FGoldenCheck Check;
	int32 HexFills = 0;
	for (const TSharedPtr<FJsonValue>& Pair : ItemsOf(FieldOf(Golden, TEXT("leaderColors"))))
	{
		const FString Fill = Check.StringAt(TEXT("a leader's fill"), ItemOf(Pair, 0));
		if (!IsHex(Fill))
		{
			continue;
		}
		HexFills++;
		const FString Label = FString::Printf(TEXT("LeaderColor(%s)"), *Fill);
		Check.SameColor(Label, FLayout::LeaderColor(FColor::FromHex(Fill)), ChannelsOf(FColor::FromHex(Check.StringAt(Label, ItemOf(Pair, 1)))));
	}
	TestTrue(TEXT("the golden has a hex fill to compare"), HexFills > 0);
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutHubFillsTest, "StoryFlow.Templates.WheelLayout.HubFillsAreTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutHubFillsTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	// The runtime fills the hub with HUB.COLOR at both ends for a fill that isn't a hex colour (the golden's red). A fill
	// here is always an FColor, so such a fill has no input here and is skipped.
	FGoldenCheck Check;
	int32 HexFills = 0;
	for (const TSharedPtr<FJsonValue>& Pair : ItemsOf(FieldOf(Golden, TEXT("hubFills"))))
	{
		const FString Fill = Check.StringAt(TEXT("a hub's fill"), ItemOf(Pair, 0));
		if (!IsHex(Fill))
		{
			continue;
		}
		HexFills++;
		const FString Label = FString::Printf(TEXT("HubFill(%s)"), *Fill);
		const TSharedPtr<FJsonValue> Expected = ItemOf(Pair, 1);
		Check.HoldKeys(Label, Expected, {TEXT("far"), TEXT("near")});
		const TPair<FColor, FColor> Fills = FLayout::HubFill(FColor::FromHex(Fill));
		Check.SameColor(Label + TEXT(".far"), Fills.Key, Check.RgbaAt(Label + TEXT(".far"), FieldOf(Expected, TEXT("far"))));
		Check.SameColor(Label + TEXT(".near"), Fills.Value, Check.RgbaAt(Label + TEXT(".near"), FieldOf(Expected, TEXT("near"))));
	}
	TestTrue(TEXT("the golden has a hex fill to compare"), HexFills > 0);
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutDarkTest, "StoryFlow.Templates.WheelLayout.DarkColoursAreTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutDarkTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	// The back's fill, the line round it and a leader's edge, the last two in the one edge colour
	FGoldenCheck Check;
	const TSharedPtr<FJsonValue> Dark = FieldOf(Golden, TEXT("dark"));
	Check.HoldKeys(TEXT("dark"), Dark, {TEXT("back"), TEXT("backEdge"), TEXT("leaderEdge")});
	Check.SameColor(TEXT("BackColor()"), FLayout::BackColor(), Check.RgbaAt(TEXT("dark.back"), FieldOf(Dark, TEXT("back"))));
	Check.SameColor(TEXT("EdgeColor() round the back"), FLayout::EdgeColor(), Check.RgbaAt(TEXT("dark.backEdge"), FieldOf(Dark, TEXT("backEdge"))));
	Check.SameColor(TEXT("EdgeColor() along a leader"), FLayout::EdgeColor(), Check.RgbaAt(TEXT("dark.leaderEdge"), FieldOf(Dark, TEXT("leaderEdge"))));
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutCasesTest, "StoryFlow.Templates.WheelLayout.EveryCaseIsTheGoldens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutCasesTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const TSharedPtr<FJsonValue> Golden = ReadGolden();
	if (!TestTrue(TEXT("the golden reads"), Golden.IsValid()))
	{
		return false;
	}
	FGoldenCheck Check;
	for (const TSharedPtr<FJsonValue>& Case : ItemsOf(FieldOf(Golden, TEXT("cases"))))
	{
		const TSharedPtr<FJsonValue> Size = FieldOf(Case, TEXT("size"));
		const double Width = Check.NumberAt(TEXT("a case's width"), ItemOf(Size, 0));
		const double Height = Check.NumberAt(TEXT("a case's height"), ItemOf(Size, 1));
		const double Gap = Check.NumberAt(TEXT("a case's gap"), FieldOf(Case, TEXT("gap")));
		const FString Label = FString::Printf(TEXT("%gx%g gap %g"), Width, Height, Gap);
		Check.Compare(Label, CaseJson(FLayout::Compute(Width, Height, Gap)), ExpectedCase(Check, Label, Case));
	}
	Check.Pass(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutHubRoundingTest, "StoryFlow.Templates.WheelLayout.HubRectRoundsANegativeHalfUpAsMathRoundDoes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutHubRoundingTest::RunTest(const FString&)
{
	// The golden can't tell JavaScript's Math.round from rounding a half away from zero or to even: they differ only on
	// a half, by a thousandth, within the golden's tolerance. A hub whose left edge falls at -0.0625 starts at -0.062 as
	// the runtime writes it, where rounding away from zero gives -0.063. Its height of 0.0625 is 0.063, where rounding
	// to even gives 0.062.
	FStoryFlowWheelGeometry G;
	G.Inner = 0.0625;
	const FStoryFlowWheelRect Hub = FStoryFlowWheelLayout::HubRect(G);
	TestEqual(TEXT("the hub's x"), Hub.X, -0.062, 1e-9);
	TestEqual(TEXT("the hub's y"), Hub.Y, -0.031, 1e-9);
	TestEqual(TEXT("the hub's width"), Hub.W, 0.125, 1e-9);
	TestEqual(TEXT("the hub's height"), Hub.H, 0.063, 1e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowWheelLayoutSpotChecksTest, "StoryFlow.Templates.WheelLayout.SpotChecks", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowWheelLayoutSpotChecksTest::RunTest(const FString&)
{
	using namespace StoryFlowWheelLayoutTests;
	const FStoryFlowWheelGeometry G = FLayout::Compute(1100, 320, 16);
	TestEqual(TEXT("Outer at 1100x320"), G.Outer, 153.6, Tolerance);
	TestEqual(TEXT("Inner at 1100x320"), G.Inner, 125.952, Tolerance);
	TestEqual(TEXT("Hy at 1100x320"), G.Hy, 153.856, Tolerance);
	TestFalse(TEXT("Slots(7) is set"), FLayout::Slots(7).IsSet());
	const TOptional<TArray<FString>> Four = FLayout::Slots(4);
	const FString Taken = Four.IsSet() ? FString::Join(Four.GetValue(), TEXT(", ")) : FString(TEXT("unset"));
	TestTrue(FString::Printf(TEXT("Slots(4) is %s"), *Taken), Taken.Equals(TEXT("right-top, right-middle, right-bottom, left-middle"), ESearchCase::CaseSensitive));
	TestEqual(TEXT("PointerTurn(350, 0)"), FLayout::PointerTurn(350, 0), 360.0, Tolerance);
	return true;
}

#endif
