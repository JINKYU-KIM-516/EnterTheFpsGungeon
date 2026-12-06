#include "FGModels.h"

#include "FGTypes.h"
#include "ProceduralMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "GameFramework/Actor.h"

namespace
{
	/** One mesh section under construction. Faces are wound the way Unreal expects from an outward hint. */
	struct FMeshBuild
	{
		TArray<FVector> V;
		TArray<int32> T;
		TArray<FVector> N; // optional exact normals (same count as V)

		int32 Add(const FVector& P) { return V.Add(P); }
		int32 Add(const FVector& P, const FVector& Normal) { N.Add(Normal.GetSafeNormal()); return V.Add(P); }

		void Tri(int32 A, int32 B, int32 C, const FVector& Outward)
		{
			// Unreal treats a triangle as front-facing when Cross(B-A, C-A) points away from the viewer.
			const FVector Cr = FVector::CrossProduct(V[B] - V[A], V[C] - V[A]);
			if (FVector::DotProduct(Cr, Outward) > 0.f)
			{
				Swap(B, C);
			}
			T.Add(A); T.Add(B); T.Add(C);
		}

		void TriAuto(int32 A, int32 B, int32 C, const FVector& Center)
		{
			Tri(A, B, C, (V[A] + V[B] + V[C]) / 3.f - Center);
		}

		void Quad(int32 A, int32 B, int32 C, int32 D, const FVector& Center)
		{
			TriAuto(A, B, C, Center);
			TriAuto(A, C, D, Center);
		}

		/** Smooth normals from the (correctly wound) faces. */
		TArray<FVector> Normals() const
		{
			if (N.Num() == V.Num())
			{
				return N;
			}
			TArray<FVector> Out;
			Out.SetNumZeroed(V.Num());
			for (int32 i = 0; i + 2 < T.Num(); i += 3)
			{
				const FVector& A = V[T[i]];
				const FVector& B = V[T[i + 1]];
				const FVector& C = V[T[i + 2]];
				const FVector Fn = -FVector::CrossProduct(B - A, C - A); // outward
				Out[T[i]] += Fn;
				Out[T[i + 1]] += Fn;
				Out[T[i + 2]] += Fn;
			}
			for (FVector& X : Out)
			{
				X = X.GetSafeNormal(KINDA_SMALL_NUMBER, FVector::UpVector);
			}
			return Out;
		}

		/** Appends another build (used to merge parts that share a colour). */
		void Append(const FMeshBuild& O)
		{
			const int32 Base = V.Num();
			if (N.Num() == Base && O.N.Num() == O.V.Num()) N.Append(O.N); else N.Reset();
			V.Append(O.V);
			for (int32 I : O.T) T.Add(I + Base);
		}
	};

	/**
	 * A "pillow": the outline (in the Y/Z plane) is inflated toward +X and -X with a rounded profile.
	 * Works for outlines that are star-shaped around Center.
	 */
	FMeshBuild Pillow(const TArray<FVector2D>& Outline, const FVector2D& Center, float Depth, int32 Rings = 7)
	{
		FMeshBuild M;
		const int32 N = Outline.Num();
		auto P3 = [](float X, const FVector2D& P) { return FVector(X, P.X, P.Y); };
		const FVector C3(0.f, Center.X, Center.Y);
		// Exact surface normal at outline index i, ring angle A (radians), side +/-1.
		auto PillowNormal = [&](int32 i, float A, int32 Side)
		{
			const FVector2D Ti = Outline[(i + 1) % N] - Outline[(i + N - 1) % N];
			const FVector2D R = Outline[i] - Center;
			const FVector dI(0.f, Ti.X, Ti.Y);
			const FVector dA(Side * Depth * FMath::Cos(A), -R.X * FMath::Sin(A), -R.Y * FMath::Sin(A));
			FVector Nrm = FVector::CrossProduct(dI, dA);
			const FVector Hint(Side * FMath::Sin(A), R.X * FMath::Cos(A), R.Y * FMath::Cos(A));
			if (FVector::DotProduct(Nrm, Hint) < 0.f) Nrm = -Nrm;
			return Nrm;
		};

		// Ring 0 is the silhouette, shared by both sides.
		TArray<int32> Ring0;
		for (int32 i = 0; i < N; ++i) Ring0.Add(M.Add(P3(0.f, Outline[i]), PillowNormal(i, 0.f, 1)));

		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			TArray<int32> Prev = Ring0;
			for (int32 r = 1; r < Rings; ++r)
			{
				const float A = float(r) / Rings * HALF_PI;
				const float S = FMath::Cos(A);
				const float D = Side * Depth * FMath::Sin(A);
				TArray<int32> Cur;
				for (int32 i = 0; i < N; ++i) Cur.Add(M.Add(P3(D, Center + (Outline[i] - Center) * S), PillowNormal(i, A, Side)));
				for (int32 i = 0; i < N; ++i)
				{
					const int32 j = (i + 1) % N;
					M.Quad(Prev[i], Prev[j], Cur[j], Cur[i], C3);
				}
				Prev = Cur;
			}
			const int32 Tip = M.Add(P3(Side * Depth, Center), FVector(Side, 0.f, 0.f));
			for (int32 i = 0; i < N; ++i)
			{
				M.TriAuto(Prev[i], Prev[(i + 1) % N], Tip, C3);
			}
		}
		return M;
	}

	/** Surface of revolution around Z from a (radius, z) profile, bottom to top. */
	FMeshBuild Lathe(const TArray<FVector2D>& Profile, int32 Segments = 28, const FVector& Offset = FVector::ZeroVector)
	{
		FMeshBuild M;
		float ZMin = TNumericLimits<float>::Max(), ZMax = -ZMin;
		for (const FVector2D& P : Profile) { ZMin = FMath::Min(ZMin, P.Y); ZMax = FMath::Max(ZMax, P.Y); }
		const FVector Center = Offset + FVector(0, 0, (ZMin + ZMax) * 0.5f);

		TArray<TArray<int32>> Rows;
		for (const FVector2D& P : Profile)
		{
			TArray<int32> Row;
			for (int32 s = 0; s < Segments; ++s)
			{
				const float A = 2.f * PI * s / Segments;
				Row.Add(M.Add(Offset + FVector(FMath::Cos(A) * P.X, FMath::Sin(A) * P.X, P.Y)));
			}
			Rows.Add(Row);
		}
		for (int32 r = 0; r + 1 < Rows.Num(); ++r)
		{
			for (int32 s = 0; s < Segments; ++s)
			{
				const int32 t = (s + 1) % Segments;
				// Hint: away from the axis at this height, plus up/down for caps.
				const FVector Mid = (M.V[Rows[r][s]] + M.V[Rows[r + 1][t]]) * 0.5f;
				FVector Axis = Offset + FVector(0, 0, Mid.Z - Offset.Z);
				const bool bFlat = FMath::IsNearlyEqual(Profile[r].Y, Profile[r + 1].Y);
				if (bFlat)
				{
					// Horizontal ring: faces up if it closes the top, down if it closes the bottom.
					Axis = Mid - FVector(0, 0, (Mid.Z < Center.Z) ? -1.f : 1.f);
				}
				M.Tri(Rows[r][s], Rows[r][t], Rows[r + 1][t], (M.V[Rows[r][s]] + M.V[Rows[r][t]] + M.V[Rows[r + 1][t]]) / 3.f - Axis);
				M.Tri(Rows[r][s], Rows[r + 1][t], Rows[r + 1][s], (M.V[Rows[r][s]] + M.V[Rows[r + 1][t]] + M.V[Rows[r + 1][s]]) / 3.f - Axis);
			}
		}
		return M;
	}

	/** Torus in the Y/Z plane (hole along X). */
	FMeshBuild Torus(const FVector& Center, float Major, float Minor, int32 Seg = 28, int32 Sides = 12)
	{
		FMeshBuild M;
		TArray<TArray<int32>> Rows;
		for (int32 i = 0; i < Seg; ++i)
		{
			const float A = 2.f * PI * i / Seg;
			const FVector Dir(0.f, FMath::Cos(A), FMath::Sin(A));
			TArray<int32> Row;
			for (int32 j = 0; j < Sides; ++j)
			{
				const float B = 2.f * PI * j / Sides;
				Row.Add(M.Add(Center + Dir * (Major + FMath::Cos(B) * Minor) + FVector(FMath::Sin(B) * Minor, 0.f, 0.f)));
			}
			Rows.Add(Row);
		}
		for (int32 i = 0; i < Seg; ++i)
		{
			const int32 i2 = (i + 1) % Seg;
			const float A = 2.f * PI * (i + 0.5f) / Seg;
			const FVector RingCenter = Center + FVector(0.f, FMath::Cos(A), FMath::Sin(A)) * Major;
			for (int32 j = 0; j < Sides; ++j)
			{
				const int32 j2 = (j + 1) % Sides;
				M.Quad(Rows[i][j], Rows[i2][j], Rows[i2][j2], Rows[i][j2], RingCenter);
			}
		}
		return M;
	}

	/** Axis-aligned box with flat faces. */
	FMeshBuild Box(const FVector& Center, const FVector& Half)
	{
		FMeshBuild M;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			for (int32 Sign = -1; Sign <= 1; Sign += 2)
			{
				FVector N = FVector::ZeroVector;
				N[Axis] = Sign;
				const int32 U = (Axis + 1) % 3, W = (Axis + 2) % 3;
				int32 Idx[4];
				const float Us[4] = { -1, 1, 1, -1 }, Ws[4] = { -1, -1, 1, 1 };
				for (int32 k = 0; k < 4; ++k)
				{
					FVector P = Center;
					P[Axis] += Sign * Half[Axis];
					P[U] += Us[k] * Half[U];
					P[W] += Ws[k] * Half[W];
					Idx[k] = M.Add(P);
				}
				M.Tri(Idx[0], Idx[1], Idx[2], N);
				M.Tri(Idx[0], Idx[2], Idx[3], N);
			}
		}
		return M;
	}

	UProceduralMeshComponent* MakeComponent(AActor* Owner, USceneComponent* Parent, float Size,
		const TArray<TPair<FMeshBuild, FLinearColor>>& Sections)
	{
		UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(Owner);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		C->SetCastShadow(false);
		C->bUseAsyncCooking = false;
		C->SetupAttachment(Parent ? Parent : Owner->GetRootComponent());
		C->SetRelativeScale3D(FVector(Size));
		for (int32 i = 0; i < Sections.Num(); ++i)
		{
			const FMeshBuild& B = Sections[i].Key;
			const TArray<FVector> Normals = B.Normals();
			// Tangents must not be parallel to the normal, or lighting breaks up into blotches.
			TArray<FProcMeshTangent> Tangents;
			Tangents.Reserve(Normals.Num());
			for (const FVector& N : Normals)
			{
				const FVector Ref = FMath::Abs(N.Z) < 0.9f ? FVector::UpVector : FVector::RightVector;
				Tangents.Add(FProcMeshTangent(FVector::CrossProduct(Ref, N).GetSafeNormal(), false));
			}
			C->CreateMeshSection_LinearColor(i, B.V, B.T, Normals, TArray<FVector2D>(), TArray<FLinearColor>(),
				Tangents, false);
			C->SetMaterial(i, FG::ColorMat(Sections[i].Value));
		}
		C->RegisterComponent();
		Owner->AddInstanceComponent(C);
		return C;
	}

	TArray<FVector2D> HeartOutline()
	{
		// Classic parametric heart, scaled to about 1 unit tall and centred.
		TArray<FVector2D> O;
		const int32 N = 72;
		for (int32 i = 0; i < N; ++i)
		{
			const float t = 2.f * PI * i / N;
			const float X = 16.f * FMath::Pow(FMath::Sin(t), 3);
			const float Y = 13.f * FMath::Cos(t) - 5.f * FMath::Cos(2 * t) - 2.f * FMath::Cos(3 * t) - FMath::Cos(4 * t);
			O.Add(FVector2D(X, Y + 2.5f) / 32.f);
		}
		return O;
	}

	TArray<FVector2D> ShieldOutline(float Scale)
	{
		// Right half from top centre to bottom tip, then mirrored.
		TArray<FVector2D> Right;
		Right.Add(FVector2D(0.f, 0.5f));
		for (int32 i = 1; i <= 6; ++i)
		{
			const float u = float(i) / 6.f;
			Right.Add(FVector2D(0.38f * u, 0.44f + 0.06f * FMath::Cos(u * HALF_PI)));   // top arches up toward the centre
		}
		for (int32 i = 1; i <= 14; ++i)
		{
			const float u = float(i) / 14.f;
			const float X = 0.38f * FMath::Cos(u * HALF_PI * 0.95f);                      // sides curve in to the tip
			const float Y = 0.44f - 1.0f * FMath::Pow(u, 1.25f);
			Right.Add(FVector2D(X, Y));
		}
		Right.Add(FVector2D(0.f, -0.6f)); // bottom tip
		TArray<FVector2D> O = Right;
		for (int32 i = Right.Num() - 2; i >= 1; --i)
		{
			O.Add(FVector2D(-Right[i].X, Right[i].Y));
		}
		// Outline must go around once: right side was top->bottom, left side bottom->top.
		for (FVector2D& P : O) P *= Scale;
		return O;
	}
}

namespace FGModels
{
	UProceduralMeshComponent* Heart(AActor* Owner, USceneComponent* Parent, float Size)
	{
		FMeshBuild Body = Pillow(HeartOutline(), FVector2D(0.f, 0.05f), 0.2f);
		return MakeComponent(Owner, Parent, Size, { { Body, FLinearColor(0.85f, 0.03f, 0.06f) } });
	}

	UProceduralMeshComponent* Shield(AActor* Owner, USceneComponent* Parent, float Size)
	{
		FMeshBuild Plate = Pillow(ShieldOutline(1.f), FVector2D(0.f, 0.05f), 0.12f);
		FMeshBuild Emblem = Pillow(ShieldOutline(0.55f), FVector2D(0.f, 0.03f), 0.17f);
		return MakeComponent(Owner, Parent, Size, {
			{ Plate, FLinearColor(0.07f, 0.2f, 0.8f) },
			{ Emblem, FLinearColor(0.75f, 0.78f, 0.85f) } });
	}

	UProceduralMeshComponent* BlankShell(AActor* Owner, USceneComponent* Parent, float Size)
	{
		// Straight body with a fully round top, like the HUD icon.
		const float R = 0.24f;
		TArray<FVector2D> Body;
		Body.Add(FVector2D(0.f, -0.5f));
		Body.Add(FVector2D(R, -0.5f));
		Body.Add(FVector2D(R, 0.5f - R));
		for (int32 i = 1; i <= 10; ++i)
		{
			const float A = HALF_PI * i / 10.f;
			Body.Add(FVector2D(R * FMath::Cos(A), 0.5f - R + R * FMath::Sin(A)));
		}
		// A darker band near the base
		TArray<FVector2D> Band;
		Band.Add(FVector2D(R * 0.99f, -0.36f));
		Band.Add(FVector2D(R + 0.025f, -0.36f));
		Band.Add(FVector2D(R + 0.025f, -0.28f));
		Band.Add(FVector2D(R * 0.99f, -0.28f));
		return MakeComponent(Owner, Parent, Size, {
			{ Lathe(Body), FLinearColor(0.45f, 0.8f, 1.f) },
			{ Lathe(Band), FLinearColor(0.2f, 0.45f, 0.7f) } });
	}

	UProceduralMeshComponent* Key(AActor* Owner, USceneComponent* Parent, float Size)
	{
		FMeshBuild Metal = Torus(FVector(0.f, 0.f, 0.3f), 0.17f, 0.055f);
		// Shaft: a rod along -Z with rounded end
		TArray<FVector2D> Rod;
		Rod.Add(FVector2D(0.f, -0.5f));
		Rod.Add(FVector2D(0.04f, -0.49f));
		Rod.Add(FVector2D(0.045f, -0.46f));
		Rod.Add(FVector2D(0.045f, 0.13f));
		Rod.Add(FVector2D(0.07f, 0.15f));
		Rod.Add(FVector2D(0.07f, 0.19f));
		Rod.Add(FVector2D(0.f, 0.19f));
		Metal.Append(Lathe(Rod, 16));
		// Teeth
		Metal.Append(Box(FVector(0.f, 0.09f, -0.42f), FVector(0.03f, 0.06f, 0.035f)));
		Metal.Append(Box(FVector(0.f, 0.075f, -0.3f), FVector(0.03f, 0.045f, 0.03f)));
		return MakeComponent(Owner, Parent, Size, { { Metal, FLinearColor(0.72f, 0.72f, 0.75f) } });
	}
}

namespace FGModels
{
	UProceduralMeshComponent* Rocket(AActor* Owner, USceneComponent* Parent, float Size)
	{
		// Built along Z, then turned so the nose points along +X.
		TArray<FVector2D> Body;
		Body.Add(FVector2D(0.f, -0.5f));
		Body.Add(FVector2D(0.09f, -0.5f));
		Body.Add(FVector2D(0.11f, -0.45f));
		Body.Add(FVector2D(0.11f, 0.12f));
		TArray<FVector2D> Nose;
		Nose.Add(FVector2D(0.11f, 0.12f));
		for (int32 i = 1; i <= 8; ++i)
		{
			const float T = i / 8.f;
			Nose.Add(FVector2D(0.11f * FMath::Cos(T * HALF_PI), 0.12f + 0.3f * FMath::Sin(T * HALF_PI)));
		}
		FMeshBuild Fins = Box(FVector(0.f, 0.f, -0.38f), FVector(0.015f, 0.22f, 0.1f));
		Fins.Append(Box(FVector(0.f, 0.f, -0.38f), FVector(0.22f, 0.015f, 0.1f)));
		UProceduralMeshComponent* C = MakeComponent(Owner, Parent, Size, {
			{ Lathe(Body, 18), FLinearColor(0.2f, 0.26f, 0.12f) },
			{ Lathe(Nose, 18), FLinearColor(0.75f, 0.12f, 0.08f) },
			{ Fins, FLinearColor(0.12f, 0.12f, 0.13f) } });
		C->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		return C;
	}
}

namespace FGModels
{
	UProceduralMeshComponent* AmmoBox(AActor* Owner, USceneComponent* Parent, float Size)
	{
		// Olive crate with a dark lid band and three brass rounds standing on top.
		FMeshBuild Crate = Box(FVector(0.f, 0.f, -0.12f), FVector(0.32f, 0.5f, 0.26f));
		FMeshBuild Trim = Box(FVector(0.f, 0.f, 0.1f), FVector(0.335f, 0.515f, 0.05f));
		Trim.Append(Box(FVector(0.33f, 0.f, -0.12f), FVector(0.01f, 0.12f, 0.08f))); // latch
		FMeshBuild Rounds;
		TArray<FVector2D> Round;
		Round.Add(FVector2D(0.f, 0.f));
		Round.Add(FVector2D(0.07f, 0.f));
		Round.Add(FVector2D(0.07f, 0.22f));
		for (int32 i = 1; i <= 6; ++i)
		{
			const float A = HALF_PI * i / 6.f;
			Round.Add(FVector2D(0.07f * FMath::Cos(A), 0.22f + 0.12f * FMath::Sin(A)));
		}
		for (int32 i = -1; i <= 1; ++i)
		{
			Rounds.Append(Lathe(Round, 12, FVector(0.f, i * 0.18f, 0.15f)));
		}
		return MakeComponent(Owner, Parent, Size, {
			{ Crate, FLinearColor(0.2f, 0.25f, 0.1f) },
			{ Trim, FLinearColor(0.08f, 0.08f, 0.07f) },
			{ Rounds, FLinearColor(0.85f, 0.62f, 0.18f) } });
	}
}
