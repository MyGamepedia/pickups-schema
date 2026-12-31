#pragma once
#include "extension.h"
namespace ps
{
struct ServerEntity
{
	int weapon = -1;
	int item = -1;
	int ammo = -1;
	int weaponField = -1;
	int itemField = -1;
	int ammoField = -1;
	int history = -1;
	int historySize = 0;
	bool player = false;
	const Item *pickup = nullptr;
	std::vector<int> hooks;
};
typedef std::unordered_map<CBaseEntity *, ServerEntity> ServerEntityMap;
extern ServerEntityMap g_ServerEntities;
int ServerWeaponId( CBaseEntity *entity );
bool History( CBaseEntity *player, int weaponId );
void SetHistory( CBaseEntity *player, int weaponId );
bool BumpHistory( CBaseEntity *player, CBaseEntity *weapon );
bool InitBumpSupport();
} // namespace ps
