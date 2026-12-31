#pragma once
namespace ps
{
// Only the missing history side effect. The SourceHook callback retains the
// original BumpWeapon unconditionally, independent of this return value.

//-----------------------------------------------------------------------------
// Purpose: Adds custom history only after the stock pickup gates succeed, preserving their short-circuit order.
//-----------------------------------------------------------------------------
template <class Access> bool MarkBumpHistory( Access &bumpAccess )
{
	if ( !bumpAccess.Valid() || bumpAccess.WeaponId() <= 15 )
	{
		return false;
	}
	if ( bumpAccess.PreventPickup() )
	{
		return false;
	}
	if ( bumpAccess.HasOwner() )
	{
		return false;
	}
	if ( !bumpAccess.CanHaveItem() )
	{
		return false;
	}
	if ( !bumpAccess.CanTouch() )
	{
		return false;
	}
	if ( bumpAccess.OwnsWeaponType() )
	{
		return false;
	}
	if ( !( bumpAccess.SpawnFlags() & 8 ) )
	{
		return false;
	}
	bumpAccess.Mark();
	return true;
}
} // namespace ps
