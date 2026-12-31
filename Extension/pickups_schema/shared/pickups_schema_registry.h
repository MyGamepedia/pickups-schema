#pragma once
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

class ConVar;
namespace ps
{
constexpr int kFirstWeapon = 16, kFirstAmmo = 17, kFirstItem = 30;
constexpr int kMaxCustomWeapons = 150, kMaxAmmo = 32;
enum WeaponFlags
{
	WeaponIcon = 1,
	QuickSwitch = 2,
	ReloadPoint = 4,
	Shotgun = 8,
	ImpulseGive = 16,
	Glock = 32,
	Crossbow = 64
};
enum ItemFlags
{
	ItemIcon = 1,
	Healthkit = 2,
	Battery = 4,
	LongJump = 8,
	Suit = 16
};
enum class ItemKind
{
	Item,
	WeaponPickup,
	AmmoPickup
};
struct Weapon
{
	std::string classname;
	int flags = WeaponIcon;
	int ironSightsType = 0;
	std::string quickSwitchConvarName;
};
struct Ammo
{
	std::string name;
	int damageType = 0;
	int tracerType = 0;
	std::string playerDamageConvarName;
	std::string npcDamageConvarName;
	std::string maxCarryConvarName;
	float physicsForceImpulse = 0;
	int flags = 0;
	int minSplashSize = 4;
	int maxSplashSize = 8;
	bool showIcon = true;
};
struct Item
{
	std::string classname;
	ItemKind kind = ItemKind::Item;
	int flags = ItemIcon;
	std::string weaponName;
	std::string ammoName;
	std::string ammoCountConvarName;
	ConVar *ammoCountConvar = nullptr;
	int weaponId = -1;
	int ammoId = -1;
};
enum class RegistryState
{
	Open,
	Finalized,
	Failed
};
class PickupsSchemaRegistry
{
public:
	PickupsSchemaRegistry();
	bool BindWeapon( Weapon entry, bool replace = false );
	bool BindItem( Item entry, bool replace = false );
	bool BindAmmo( Ammo entry, bool replace = false );
	// Transactional resolution: a failed reference never publishes partial IDs.
	bool Finalize( const std::function<ConVar *( const std::string & )> &resolve );
	const Weapon *GetWeapon( int id ) const;
	const Item *GetItem( int id ) const;
	const Ammo *GetAmmo( int id ) const;
	int WeaponId( const std::string &name ) const;
	int ItemId( const std::string &name ) const;
	int AmmoId( const std::string &name ) const;
	bool HasWeaponFlag( int id, int flag ) const;
	RegistryState State() const
	{
		return state_;
	}
	const std::string &Error() const
	{
		return error_;
	}
	const std::vector<Weapon> &Weapons() const
	{
		return weapons_;
	}
	const std::vector<Item> &Items() const
	{
		return items_;
	}
	const std::vector<Ammo> &Ammunition() const
	{
		return ammo_;
	}

private:
	//-----------------------------------------------------------------------------
	// Purpose: Records the latest registration error without changing the registry state.
	//-----------------------------------------------------------------------------
	bool Reject( const std::string &reason )
	{
		error_ = reason;
		return false;
	}
	RegistryState state_ = RegistryState::Open;
	std::string error_;
	std::vector<Weapon> weapons_;
	std::vector<Item> items_;
	std::vector<Ammo> ammo_;
	std::unordered_map<std::string, int> weaponIds_, itemIds_, ammoIds_;
};
} // namespace ps
extern ps::PickupsSchemaRegistry g_PickupsSchema;
