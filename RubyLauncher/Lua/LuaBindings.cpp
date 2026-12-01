#include "LuaBindings.h"
#include "Common/ModNetBus.h"
#include "Common/ModPaths.h"
#include "Common/ModStore.h"
#include "Registry/Biome/BiomeRegistry.h"
#include "Registry/Dimension/DimensionRegistry.h"
#include "Registry/Dimension/PortalRegistry.h"
#include "Loader.h"

#include <cstdlib>
#include <map>
#include <vector>

#include "ServerPlayerGameMode.h"
#include "ServerPlayer.h"
#include "LivingEntity.h"
#include "PlayerList.h"
#include "MinecraftServer.h"
#include "LevelSettings.h"
#include "CommandDispatcher.h"
#include "Level.h"
#include "PlayerConnection.h"
#include "Tile.h"
#include "Minecraft.h"
#include "ClientConnection.h"
#include "CustomPayloadPacket.h"

/* Server Includes */

#include "PlayerAbilitiesPacket.h"
#include "ServerLevel.h"
#include "Item.h"
#include "MobEffect.h"
#include "MobEffectInstance.h"

#include "Registry/Item/ItemRegistry.h"
#include "Registry/Item/ItemFactory.h"
#include "Registry/Block/BlockRegistry.h"
#include "Registry/Block/PlantRegistry.h"
#include "Registry/Block/SaplingRegistry.h"
#include "Registry/Recipe/RecipeRegistry.h"
#include "Registry/WorldGen/OreFeatureRegistry.h"
#include "Registry/WorldGen/TreeFeatureRegistry.h"
#include "Registry/WorldGen/FeatureRegistry.h"
#include "Loader.h"
#include "Registry/Item/TierRegistry.h"
#include "Registry/Item/ArmorMaterialRegistry.h"
#include "Registry/IDs.h"

#include "Server/Events/Item/ItemCompleteUseEvent.h"
#include "Server/Events/Item/ItemInteractEvent.h"
#include "Server/Events/Item/ItemInteractEntityEvent.h"
#include "Server/Events/Player/PlayerBlockBreakEvent.h"
#include "Server/Events/Player/PlayerBlockPlaceEvent.h"
#include "Server/Events/Player/PlayerConnectionEvent.h"
#include "Server/Events/Player/PlayerJoinEvent.h"
#include "Server/Events/Player/PlayerFlightStartedEvent.h"
#include "Server/Events/Player/PlayerFlightEndedEvent.h"

#include "../../Minecraft.Client/ServerLevel.h"
#include "../../Minecraft.Client/ServerPlayer.h"
#include "../../Minecraft.World/AABB.h"
#include "../../Minecraft.World/DamageSource.h"
#include "../../Minecraft.World/ItemEntity.h"
#include "../../Minecraft.World/ItemInstance.h"
#include "../../Minecraft.World/Entity.h"
#include "../../Minecraft.World/Level.h"
#include "../../Minecraft.World/LightningBolt.h"
#include "../../Minecraft.World/MobEffect.h"
#include "../../Minecraft.World/MobEffectInstance.h"
#include "../../Minecraft.World/Tile.h"
#include "../Registry/IDs.h"
#include "../Server/Events/Block/BlockTickEvent.h"
#include "../Server/Events/Block/BlockUseEvent.h"
#include "../Server/Events/Item/ItemTickEvent.h"
#include "../Server/Events/Player/PlayerHurtEvent.h"
#include "Common/EventSystem/ClientTickEvent.h"
#include "Common/EventSystem/EventBus.h"
#include "Common/EventSystem/ServerTickEvent.h"
#include "Common/RubyUtils.h"
#include "LuaStructs.h"

namespace
{
	void readRecipeOptions(sol::object options, int &count, int &aux, RecipeRegistry::Group &group)
	{
		count = 1;
		aux = -1;
		group = Recipy::eGroupType_Decoration;

		if (!options.valid() || !options.is<sol::table>()) return;

		sol::table table = options.as<sol::table>();

		sol::optional<int> countValue = table["count"];
		if (countValue && countValue.value() > 0) count = countValue.value();

		sol::optional<int> auxValue = table["aux"];
		if (auxValue && auxValue.value() >= 0) aux = auxValue.value();

		sol::optional<RecipeRegistry::Group> enumGroup = table["group"];
		if (enumGroup)
		{
			const int value = static_cast<int>(enumGroup.value());
			if (value >= Recipy::eGroupType_First && value < Recipy::eGroupType_Max)
			{
				group = static_cast<RecipeRegistry::Group>(value);
			}
			else
			{
				Loader::_debugPrint("recipe: unknown crafting group " + std::to_string(value) + ", using Decoration");
			}
			return;
		}

		sol::optional<int> groupValue = table["group"];
		if (groupValue)
		{
			const int value = groupValue.value();
			if (value >= Recipy::eGroupType_First && value < Recipy::eGroupType_Max)
			{
				group = static_cast<RecipeRegistry::Group>(value);
			}
			else
			{
				Loader::_debugPrint("recipe: unknown crafting group " + std::to_string(value) + ", using Decoration");
			}
		}
	}

	bool luaStringArrayToVector(sol::object value, std::vector<std::string> &out, const char *context)
	{
		if (!value.is<sol::table>())
		{
			Loader::_debugPrint(std::string(context) + ": expected a table of strings");
			return false;
		}
		lua_State *L = value.lua_state();
		value.push();
		const int tableIndex = lua_gettop(L);
		const lua_Unsigned n = lua_rawlen(L, tableIndex);
		out.reserve(static_cast<size_t>(n));
		for (lua_Unsigned i = 1; i <= n; ++i)
		{
			lua_rawgeti(L, tableIndex, static_cast<lua_Integer>(i));
			if (lua_type(L, -1) != LUA_TSTRING)
			{
				lua_pop(L, 1);
				lua_pop(L, 1);
				Loader::_debugPrint(std::string(context) + ": entry " + std::to_string(i) + " must be a string");
				return false;
			}
			out.emplace_back(lua_tostring(L, -1));
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		return true;
	}

	bool luaTableToStringMap(sol::object value, std::map<std::string, std::string> &out, const char *context)
	{
		if (!value.is<sol::table>())
		{
			Loader::_debugPrint(std::string(context) + ": expected a key table");
			return false;
		}
		lua_State *L = value.lua_state();
		value.push();
		lua_pushnil(L);
		while (lua_next(L, -2) != 0)
		{
			if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING)
			{
				out[lua_tostring(L, -2)] = lua_tostring(L, -1);
			}
			else
			{
				Loader::_debugPrint(std::string(context) + ": keys and values must be strings");
				lua_pop(L, 2);
				lua_pop(L, 1);
				return false;
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		return true;
	}
Loader *rubyLoader()
	{
		return Loader::getInstance();
	}

	Scheduler &schedulerFor(lua_State *L)
	{
		static Scheduler fallbackScheduler;
		Loader *loader = rubyLoader();
		if (loader == nullptr) return fallbackScheduler;
		if (L == loader->luaClient.lua_state()) return loader->m_clientScheduler;
		return loader->m_serverScheduler;
	}

	sol::object callModByName(sol::this_state state, const std::string &modId, const std::string &fnName, sol::variadic_args args)
	{
		Loader *loader = rubyLoader();
		if (loader == nullptr) return sol::lua_nil_t{};
		RubyMod *mod = loader->findMod(modId);
		if (mod == nullptr)
		{
			Loader::_debugPrint("callMod: unknown mod '" + modId + "'");
			return sol::lua_nil_t{};
		}

		lua_State *L = state.lua_state();
		sol::protected_function fn;
		try
		{
		    if (L == loader->luaServer.lua_state()) {
		        fn = mod->getServerFunction(fnName);
		    } else if (L == loader->luaClient.lua_state()) {
		        fn = mod->getClientFunction(fnName);
		    } else {
		        fn = mod->getStartupFunction(fnName);
		    }
		}
		catch (const sol::error &e)
		{
			Loader::_debugPrint("callMod: error resolving '" + modId + "." + fnName + "': " + e.what());
			return sol::lua_nil_t{};
		}

		if (!fn.valid())
		{
			Loader::_debugPrint("callMod: mod '" + modId + "' has no function '" + fnName + "'");
			return sol::lua_nil_t{};
		}

		std::vector<sol::object> argv;
		for (sol::object arg : args) argv.push_back(arg);
		auto result = fn(sol::as_args(argv));
		if (!result.valid())
		{
			Loader::_debugPrint("callMod: error calling '" + modId + "." + fnName + "': " + safeLuaErrorText(result));
			return sol::lua_nil_t{};
		}
		if (result.return_count() == 0) return sol::lua_nil_t{};
		return result.get<sol::object>(0);
	}

	sol::table makeModHandle(lua_State *L, const std::string &modId)
	{
		sol::table handle(L, sol::create);
		handle["modId"] = modId;
		handle["call"] = [modId](sol::this_state state, const std::string &fnName, sol::variadic_args args) -> sol::object {
			Loader *loader = rubyLoader();
			if (loader == nullptr) return sol::lua_nil_t{};
			return callModByName(state, modId, fnName, args);
		};
		return handle;
	}

	std::vector<std::string> variadicArgsToStrings(sol::variadic_args args)
	{
		std::vector<std::string> result;
		for (sol::object arg : args)
		{
			if (arg.is<std::string>()) result.push_back(arg.as<std::string>());
		}
		return result;
	}

	bool rubyNetSendServer(Loader *loader, sol::variadic_args args)
	{
		std::vector<sol::object> argv;
		for (sol::object arg : args) argv.push_back(arg);
		if (argv.size() < 2) return false;
		ServerPlayer *player = nullptr;
		size_t offset = 0;
		if (argv[0].is<ServerPlayer>())
		{
			player = argv[0].as<ServerPlayer *>();
			offset = 1;
		}
		if (argv.size() < offset + 2) return false;
		sol::object channelObj = argv[offset];
		sol::object dataObj = argv[offset + 1];
		if (!channelObj.is<std::string>() || !dataObj.is<std::string>()) return false;
		std::wstring identifier = L"ruby:" + RubyPaths::toWide(channelObj.as<std::string>());
		byteArray payload = stringToByteArray(dataObj.as<std::string>());
		if (player != nullptr)
		{
			if (player->connection != nullptr)
			{
				player->connection->send(std::make_shared<CustomPayloadPacket>(identifier, payload));
			}
			return true;
		}

		if (loader->m_server == nullptr || loader->m_server->getPlayers() == nullptr) return false;
		for (auto &p : loader->m_server->getPlayers()->players)
		{
			if (p != nullptr && p->connection != nullptr)
			{
				p->connection->send(std::make_shared<CustomPayloadPacket>(identifier, payload));
			}
		}
		return true;
	}

	bool rubyNetSendClient(sol::variadic_args args)
	{
		std::vector<sol::object> argv;
		for (sol::object arg : args) argv.push_back(arg);
		if (argv.size() < 2) return false;
		if (!argv[0].is<std::string>() || !argv[1].is<std::string>()) return false;
		Minecraft *mc = Minecraft::GetInstance();
		if (mc == nullptr) return false;
		ClientConnection *conn = mc->getConnection(0);
		if (conn == nullptr) return false;
		std::wstring identifier = L"ruby:" + RubyPaths::toWide(argv[0].as<std::string>());
		conn->send(std::make_shared<CustomPayloadPacket>(identifier, stringToByteArray(argv[1].as<std::string>())));
		return true;
	}

	bool rubyNetSend(lua_State *L, sol::variadic_args args)
	{
		Loader *loader = rubyLoader();
		if (loader == nullptr) return false;
		if (L == loader->luaServer.lua_state()) return rubyNetSendServer(loader, args);
		return rubyNetSendClient(args);
	}
}

void LuaBindings::bindCommonFunctions(const std::vector<sol::state*> &luaStates) {
    for (sol::state* lua : luaStates) {
        sol::table logTable = lua->create_table();
        logTable["info"] = [](const std::string &message) {
            Loader::log(message);
        };
        logTable["warn"] = [](const std::string &message) {
            Loader::log("Warning: " + message);
        };
        logTable["error"] = [](const std::string &message) {
            Loader::log("Error: " + message);
        };
        sol::table logMeta = lua->create_table();
        logMeta[sol::meta_function::call] = [](sol::table, const std::string &message) {
            Loader::log(message);
        };
        logTable[sol::metatable_key] = logMeta;
        (*lua)["log"] = logTable;

        lua->set_function("logFile", [](const std::string &message) {
            Loader::writeToLog(message);
        });

        lua->set_function("schedule", [](double delayTicks, sol::protected_function fn, sol::this_state state) {
            return schedulerFor(state.lua_state()).schedule(delayTicks, std::move(fn));
        });

        lua->set_function("scheduleEvery", [](double intervalTicks, sol::protected_function fn, sol::this_state state) {
            return schedulerFor(state.lua_state()).scheduleEvery(intervalTicks, std::move(fn));
        });

        lua->set_function("cancelTask", [](int id, sol::this_state state) {
            schedulerFor(state.lua_state()).cancel(id);
            return true;
        });

        lua->set_function("registerEvent",
            [](const std::string& event_name, sol::function callback, sol::this_state state) {
                Loader *loader = rubyLoader();
                bool serverSide = loader != nullptr && state.lua_state() == loader->luaServer.lua_state();
                EventBus::Get().registerListener(event_name, sol::protected_function(std::move(callback)), serverSide);
            }
        );

        lua->new_usertype<CancellableRubyEvent>("CancellableRubyEvent",
            "setCancelled", &CancellableRubyEvent::setCancelled,
            "isCancelled", &CancellableRubyEvent::isCancelled,
            sol::base_classes, sol::bases<RubyEvent>()
        );

        lua->new_usertype<RubyEvent>("RubyEvent",
            "name", &RubyEvent::eventName
        );

        Loader *loader = rubyLoader();
        if (loader != nullptr && lua->lua_state() == loader->luaServer.lua_state())
        {
            lua->new_usertype<ServerTickEvent>("ServerTickEvent",
                "server", &ServerTickEvent::server,
                "tickCount", &ServerTickEvent::tickCount
            );
        }

        lua->new_usertype<ClientTickEvent>("ClientTickEvent",
            "tickCount", &ClientTickEvent::tickCount
        );

        if (loader != nullptr && lua->lua_state() == loader->luaServer.lua_state())
        {
            lua->new_usertype<ModNetEvent>("ModNetEvent",
                "player", &ModNetEvent::player,
                "channel", &ModNetEvent::channel,
                "data", &ModNetEvent::data
            );
        }
        else
        {
            lua->new_usertype<ModNetEvent>("ModNetEvent",
                "channel", &ModNetEvent::channel,
                "data", &ModNetEvent::data
            );
        }

        lua->set_function("callMod", [](sol::this_state state, const std::string &modId, const std::string &fnName, sol::variadic_args args) -> sol::object {
            return callModByName(state, modId, fnName, args);
        });

        sol::table modsTable = lua->create_table();
        sol::table modsMeta = lua->create_table();
        modsMeta[sol::meta_function::index] = [](sol::this_state state, sol::object key) -> sol::object {
            if (!key.is<std::string>()) return sol::lua_nil_t{};
            Loader *loader = rubyLoader();
            if (loader == nullptr || loader->findMod(key.as<std::string>()) == nullptr) return sol::lua_nil_t{};
            return makeModHandle(state.lua_state(), key.as<std::string>());
        };
        modsTable[sol::metatable_key] = modsMeta;
        (*lua)["mods"] = modsTable;
        sol::table netTable = lua->create_table();
        netTable["listen"] = [](const std::string &channel, sol::protected_function fn, sol::this_state state) -> bool {
            Loader *loader = rubyLoader();
            if (loader == nullptr || channel.empty() || !fn.valid()) return false;
            if (state.lua_state() == loader->luaClient.lua_state())
            {
                ModNetBus::Get().listenClient(channel, std::move(fn));
            }
            else
            {
                ModNetBus::Get().listenServer(channel, std::move(fn));
            }
            return true;
        };
        netTable["send"] = [](sol::this_state state, sol::variadic_args args) -> bool {
            return rubyNetSend(state.lua_state(), args);
        };
        (*lua)["net"] = netTable;
        lua->new_usertype<LuaVec3>("Vec3",
            sol::constructors<LuaVec3(double, double, double)>(),
            "x", &LuaVec3::x,
            "y", &LuaVec3::y,
            "z", &LuaVec3::z,
            "distanceTo", &LuaVec3::distanceTo,
            sol::meta_function::to_string, &LuaVec3::toString,
            sol::meta_function::addition, &LuaVec3::addition,
            sol::meta_function::subtraction, &LuaVec3::subtraction,
            sol::meta_function::multiplication, &LuaVec3::multiplication,
            sol::meta_function::division, &LuaVec3::division
        );

        lua->new_usertype<CompoundTag>("CompoundTag",
            sol::constructors<CompoundTag()>(),
            "setNumber", [](CompoundTag& tag, const std::string &key, double value) {
                tag.putDouble(RubyUtils::toWString(key), value);
            },
            "getNumber", [](CompoundTag& tag, const std::string &key) {
                return tag.getDouble(RubyUtils::toWString(key));
            },
            "setBool", [](CompoundTag& tag, const std::string &key, bool value) {
                tag.putBoolean(RubyUtils::toWString(key), value);
            },
            "getBool", [](CompoundTag& tag, const std::string &key) {
                return tag.getBoolean(RubyUtils::toWString(key));
            },
            "setString", [](CompoundTag& tag, const std::string &key, std::string value) {
                tag.putString(RubyUtils::toWString(key), RubyUtils::toWString(value));
            },
            "getString", [](CompoundTag& tag, const std::string &key) {
                return RubyUtils::toString(tag.getString(RubyUtils::toWString(key)));
            },
            "putTag", [](CompoundTag& tag, const std::string &key, CompoundTag& value) {
                tag.putCompound(RubyUtils::toWString(key), dynamic_cast<CompoundTag *>(value.copy()));
            },
            "getTag", [](CompoundTag& tag, const std::string &key) {
                auto k = RubyUtils::toWString(key);
                return tag.contains(k) ? tag.getCompound(k) : nullptr;
            }
        );

        lua->new_usertype<LuaBlock>("Block",
            "new", [](const LuaVec3 * vec, int blkid, int aux) {
                return makeLuaBlock(*vec, blkid, aux);
            },
            "pos", &LuaBlock::pos,
            "id", sol::property(&LuaBlock::getID),
            "oid", sol::property(&LuaBlock::getOID)
        );

        (*lua)["Effect"] = lua->create_table_with(
            // Positive effects
            "Speed",            MobEffect::movementSpeed->id,
            "Haste",            MobEffect::digSpeed->id,
            "Strength",         MobEffect::damageBoost->id,
            "Healing",          MobEffect::heal->id,
            "JumpBoost",        MobEffect::jump->id,
            "Regeneration",     MobEffect::regeneration->id,
            "Resistance",       MobEffect::damageResistance->id,
            "FireResistance",   MobEffect::fireResistance->id,
            "WaterBreathing",   MobEffect::waterBreathing->id,
            "Invisibility",     MobEffect::invisibility->id,
            "NightVision",      MobEffect::nightVision->id,
            "HealthBoost",      MobEffect::healthBoost->id,
            "Absorption",       MobEffect::absorption->id,
            "Saturation",       MobEffect::saturation->id,

            // Negative effects
            "Slowness",         MobEffect::movementSlowdown->id,
            "MiningFatigue",    MobEffect::digSlowdown->id,
            "Harming",          MobEffect::harm->id,
            "Nausea",           MobEffect::confusion->id,
            "Blindness",        MobEffect::blindness->id,
            "Hunger",           MobEffect::hunger->id,
            "Weakness",         MobEffect::weakness->id,
            "Poison",           MobEffect::poison->id,
            "Wither",           MobEffect::wither->id
        );

        lua->set_function("registerOreFeature", [](sol::this_environment env, const std::string &oreId, const std::string &block, sol::optional<sol::object> options) -> bool
        {
            sol::environment& modEnv = env;
            std::string modId = modEnv["modId"];

            int size = 8, dimension = OreFeatureRegistry::DIMENSION_ALL, yMin = 0, yMax = Level::genDepth, count = 8;
            std::string target = "minecraft:stone";

            if (options.has_value() && options->valid() && options->is<sol::table>())
            {
                sol::table t = options->as<sol::table>();

                sol::optional<int> sizeValue = t["size"];
                if (sizeValue && sizeValue.value() > 0) size = sizeValue.value();

                sol::optional<int> dimensionValue = t["dimension"];
                if (dimensionValue) dimension = dimensionValue.value();

                sol::optional<int> yMinValue = t["yMin"];
                if (yMinValue && yMinValue.value() >= 0) yMin = yMinValue.value();

                sol::optional<int> yMaxValue = t["yMax"];
                if (yMaxValue && yMaxValue.value() > 0) yMax = yMaxValue.value();

                sol::optional<int> countValue = t["count"];
                if (countValue && countValue.value() > 0) count = countValue.value();

                sol::optional<std::string> targetValue = t["target"];
                if (targetValue && !targetValue.value().empty()) target = targetValue.value();
            }
            return OreFeatureRegistry::registerOre(modId, oreId, block, size, target, dimension, yMin, yMax, count);
        });

        lua->set_function("registerTreeFeature", [](sol::this_environment env, const std::string &treeId, const std::string &shape, sol::optional<sol::object> options) -> bool
        {
            sol::environment& modEnv = env;
            std::string modId = modEnv["modId"];

            std::string trunk, leaves, biome;
            int count = 1, height = 0;

            if (options.has_value() && options->valid() && options->is<sol::table>())
            {
                sol::table t = options->as<sol::table>();

                sol::optional<std::string> trunkValue = t["trunk"];
                if (trunkValue && !trunkValue.value().empty()) trunk = trunkValue.value();

                sol::optional<std::string> leavesValue = t["leaves"];
                if (leavesValue && !leavesValue.value().empty()) leaves = leavesValue.value();

                sol::optional<std::string> biomeValue = t["biome"];
                if (biomeValue && !biomeValue.value().empty()) biome = biomeValue.value();

                sol::optional<int> countValue = t["count"];
                if (countValue && countValue.value() > 0) count = countValue.value();

                sol::optional<int> heightValue = t["height"];
                if (heightValue && heightValue.value() > 0) height = heightValue.value();
            }
            return TreeFeatureRegistry::registerTree(modId, treeId, shape, trunk, leaves, biome, count, height);
        });

        lua->new_usertype<FeatureContext>("FeatureContext",
            "x", sol::property(&FeatureContext::getX),
            "y", sol::property(&FeatureContext::getY),
            "z", sol::property(&FeatureContext::getZ),
            "set", [](FeatureContext &context, int dx, int dy, int dz, sol::object block, sol::optional<int> aux)
            {
                const int tile = block.get_type() == sol::type::number ? static_cast<int>(block.as<double>()) : FeatureRegistry::blockId(block.as<std::string>());
                if (tile > 0) context.set(dx, dy, dz, tile, aux.value_or(0));
            },
            "replace", [](FeatureContext &context, int dx, int dy, int dz, sol::object block, sol::optional<int> aux)
            {
                const int tile = block.get_type() == sol::type::number ? static_cast<int>(block.as<double>()) : FeatureRegistry::blockId(block.as<std::string>());
                if (tile > 0) context.replace(dx, dy, dz, tile, aux.value_or(0));
            },
            "fill", [](FeatureContext &context, int x0, int y0, int z0, int x1, int y1, int z1, sol::object block, sol::optional<int> aux)
            {
                const int tile = block.get_type() == sol::type::number ? static_cast<int>(block.as<double>()) : FeatureRegistry::blockId(block.as<std::string>());
                if (tile > 0) context.fill(x0, y0, z0, x1, y1, z1, tile, aux.value_or(0));
            },
            "get", &FeatureContext::get,
            "isAir", &FeatureContext::isAir,
            "height", &FeatureContext::height,
            "randomInt", &FeatureContext::randomInt,
            "randomFloat", &FeatureContext::randomFloat,
            "block", [](FeatureContext &, const std::string &name) { return FeatureRegistry::blockId(name); }
        );

        lua->set_function("registerFeature", [](sol::this_environment env, const std::string &featureId, sol::optional<sol::object> options) -> bool
        {
            sol::environment &modEnv = env;
            const std::string modId = modEnv["modId"];

            FeatureDefinition definition;
            definition.modId = modId;
            definition.featureId = featureId;

            if (!options.has_value() || !options->valid() || !options->is<sol::table>())
            {
                Loader::_debugPrint("feature " + modId + ":" + featureId + ": an options table with a place function is required");
                return false;
            }

            sol::table t = options->as<sol::table>();

            definition.count = t.get_or("count", definition.count);
            definition.chance = t.get_or("chance", definition.chance);

            sol::optional<sol::object> biomes = t["biomes"];
            if (biomes && biomes->valid())
            {
                if (biomes->is<std::string>()) definition.biomes.push_back(biomes->as<std::string>());
                else if (biomes->is<sol::table>())
                {
                    sol::table list = biomes->as<sol::table>();
                    for (size_t i = 1; i <= list.size(); i++)
                    {
                        sol::object entry = list[i];
                        if (entry.valid() && entry.is<std::string>()) definition.biomes.push_back(entry.as<std::string>());
                    }
                }
            }

            sol::optional<sol::object> dimensions = t["dimensions"];
            if (dimensions && dimensions->valid())
            {
                if (dimensions->is<std::string>()) definition.dimensions.push_back(dimensions->as<std::string>());
                else if (dimensions->is<sol::table>())
                {
                    sol::table list = dimensions->as<sol::table>();
                    for (size_t i = 1; i <= list.size(); i++)
                    {
                        sol::object entry = list[i];
                        if (!entry.valid()) continue;
                        if (entry.is<std::string>()) definition.dimensions.push_back(entry.as<std::string>());
                        else if (entry.get_type() == sol::type::number) definition.dimensions.push_back(std::to_string(static_cast<int>(entry.as<double>())));
                    }
                }
            }

            sol::optional<sol::object> placement = t["placement"];
            if (placement && placement->valid() && placement->is<sol::table>())
            {
                sol::table p = placement->as<sol::table>();

                const std::string mode = p.get_or<std::string>("mode", "surface");
                if (mode == "range") definition.placement.mode = FeaturePlacement::RANGE;
                else if (mode == "fixed") definition.placement.mode = FeaturePlacement::FIXED;
                else definition.placement.mode = FeaturePlacement::SURFACE;

                definition.placement.minY = p.get_or("min", definition.placement.minY);
                definition.placement.maxY = p.get_or("max", definition.placement.maxY);

                sol::optional<sol::object> ground = p["ground"];
                if (ground && ground->valid())
                {
                    if (ground->is<std::string>()) definition.placement.ground.push_back(ground->as<std::string>());
                    else if (ground->is<sol::table>())
                    {
                        sol::table list = ground->as<sol::table>();
                        for (size_t i = 1; i <= list.size(); i++)
                        {
                            sol::object entry = list[i];
                            if (entry.valid() && entry.is<std::string>()) definition.placement.ground.push_back(entry.as<std::string>());
                        }
                    }
                }
            }

            sol::protected_function handler = t["place"];
            if (!handler.valid())
            {
                Loader::_debugPrint("feature " + modId + ":" + featureId + ": a place function is required");
                return false;
            }

            definition.builder = [handler](FeatureContext &context) mutable -> bool
            {
                sol::protected_function_result result = handler(&context);
                if (!result.valid())
                {
                    sol::error error = result;
                    Loader::_debugPrint(std::string("feature: place failed: ") + error.what());
                    return false;
                }
                return true;
            };

            return FeatureRegistry::registerFeature(definition);
        });

        lua->set_function("registerBiome", [](sol::this_environment env, const std::string &biomeId, sol::optional<sol::object> options) -> bool
        {
            sol::environment& modEnv = env;
            std::string modId = modEnv["modId"];

            BiomeDefinition definition;
            definition.modId = modId;
            definition.biomeId = biomeId;

            if (options.has_value() && options->valid() && options->is<sol::table>())
            {
                sol::table t = options->as<sol::table>();

                sol::optional<std::string> nameValue = t["name"];
                if (nameValue && !nameValue.value().empty()) definition.name = nameValue.value();

                sol::optional<std::string> surfaceValue = t["surface"];
                if (surfaceValue && !surfaceValue.value().empty()) definition.surface = surfaceValue.value();

                sol::optional<std::string> fillerValue = t["filler"];
                if (fillerValue && !fillerValue.value().empty()) definition.filler = fillerValue.value();

                sol::optional<double> depthValue = t["depth"];
                if (depthValue) definition.depth = static_cast<float>(depthValue.value());

                sol::optional<double> scaleValue = t["scale"];
                if (scaleValue) definition.scale = static_cast<float>(scaleValue.value());

                sol::optional<double> temperatureValue = t["temperature"];
                if (temperatureValue) definition.temperature = static_cast<float>(temperatureValue.value());

                sol::optional<double> downfallValue = t["downfall"];
                if (downfallValue) definition.downfall = static_cast<float>(downfallValue.value());

                sol::optional<bool> snowValue = t["snow"];
                if (snowValue) definition.snow = snowValue.value();

                sol::optional<bool> rainValue = t["rain"];
                if (rainValue) definition.rain = rainValue.value();

                sol::optional<bool> overworldValue = t["isOverworldBiome"];
                if (overworldValue) definition.isOverworldBiome = overworldValue.value();

                auto readCount = [](sol::table &table, const char *key, int &out)
                {
                    sol::optional<int> value = table[key];
                    if (value) out = value.value() < 0 ? 0 : value.value();
                };

                readCount(t, "grassCount", definition.grassCount);
                readCount(t, "flowerCount", definition.flowerCount);
                readCount(t, "deadBushCount", definition.deadBushCount);
                readCount(t, "cactusCount", definition.cactusCount);
                readCount(t, "reedsCount", definition.reedsCount);
                readCount(t, "mushroomCount", definition.mushroomCount);
                readCount(t, "waterlilyCount", definition.waterlilyCount);
                readCount(t, "sandCount", definition.sandCount);
                readCount(t, "clayCount", definition.clayCount);
                readCount(t, "gravelCount", definition.gravelCount);

                sol::optional<int> sizeValue = t["size"];
                if (sizeValue) definition.size = sizeValue.value();

                sol::optional<double> frequencyValue = t["frequency"];
                if (frequencyValue) definition.frequency = static_cast<float>(frequencyValue.value());

                sol::optional<std::string> tallGrassValue = t["tallGrass"];
                if (tallGrassValue) definition.tallGrass = tallGrassValue.value();

                auto readColour = [](sol::table &table, const char *key, int &out)
                {
                    sol::optional<sol::object> value = table[key];
                    if (!value || !value->valid()) return;

                    if (value->get_type() == sol::type::number)
                    {
                        out = static_cast<int>(value->as<double>()) & 0xffffff;
                    }
                    else if (value->get_type() == sol::type::string)
                    {
                        std::string text = value->as<std::string>();
                        if (!text.empty() && text[0] == '#') text.erase(0, 1);
                        if (!text.empty()) out = static_cast<int>(strtol(text.c_str(), nullptr, 16)) & 0xffffff;
                    }
                };

                readColour(t, "grassColor", definition.grassColor);
                readColour(t, "foliageColor", definition.foliageColor);
                readColour(t, "waterColor", definition.waterColor);
                readColour(t, "skyColor", definition.skyColor);

                sol::optional<sol::object> mobSpawnsValue = t["mobSpawns"];
                if (mobSpawnsValue && mobSpawnsValue->valid() && mobSpawnsValue->is<sol::table>())
                {
                    sol::table spawnTable = mobSpawnsValue->as<sol::table>();

                    for (const auto &entry : spawnTable)
                    {
                        if (!entry.second.valid() || !entry.second.is<sol::table>()) continue;

                        sol::table spawn = entry.second.as<sol::table>();

                        sol::optional<std::string> mobValue = spawn["mob"];
                        if (!mobValue || mobValue.value().empty())
                        {
                            Loader::_debugPrint("biome " + modId + ":" + biomeId + ": a mobSpawns entry needs a mob name");
                            continue;
                        }

                        BiomeMobSpawn spec;
                        spec.mob = mobValue.value();

                        sol::optional<std::string> categoryValue = spawn["category"];
                        if (categoryValue && !categoryValue.value().empty()) spec.category = categoryValue.value();

                        sol::optional<int> weightValue = spawn["weight"];
                        if (weightValue) spec.weight = weightValue.value();

                        sol::optional<int> minValue = spawn["min"];
                        if (minValue) spec.minCount = minValue.value();

                        sol::optional<int> maxValue = spawn["max"];
                        if (maxValue) spec.maxCount = maxValue.value();

                        definition.mobSpawns.push_back(spec);
                    }
                }
            }

            if (definition.name.empty()) definition.name = biomeId;
            return BiomeRegistry::registerBiome(definition);
        });

        lua->set_function("registerDimension", [](sol::this_environment env, const std::string &dimensionId, sol::optional<sol::object> options) -> bool
        {
            sol::environment& modEnv = env;
            std::string modId = modEnv["modId"];

            DimensionDefinition definition;
            definition.modId = modId;
            definition.dimensionId = dimensionId;

            if (options.has_value() && options->valid() && options->is<sol::table>())
            {
                sol::table t = options->as<sol::table>();

                sol::optional<int> slotValue = t["slot"];
                if (slotValue)
                {
                    definition.slot = slotValue.value();
                    definition.hasSlot = true;
                }

                sol::optional<std::string> biomeValue = t["biome"];
                if (biomeValue) definition.biome = biomeValue.value();

                sol::optional<std::string> generatorValue = t["generator"];
                if (generatorValue) definition.generator = generatorValue.value();

                sol::optional<sol::object> terrainValue = t["terrain"];
                if (terrainValue && terrainValue->valid() && terrainValue->is<sol::table>())
                {
                    sol::table terrain = terrainValue->as<sol::table>();

                    definition.terrain.stone = terrain.get_or<std::string>("stone", definition.terrain.stone);
                    definition.terrain.surface = terrain.get_or<std::string>("surface", definition.terrain.surface);
                    definition.terrain.filler = terrain.get_or<std::string>("filler", definition.terrain.filler);

                    definition.terrain.baseHeight = terrain.get_or("baseHeight", definition.terrain.baseHeight);
                    definition.terrain.heightVariation = terrain.get_or("heightVariation", definition.terrain.heightVariation);
                    definition.terrain.relief = terrain.get_or("relief", definition.terrain.relief);

                    definition.terrain.soilDepth = terrain.get_or("soilDepth", definition.terrain.soilDepth);
                    definition.terrain.baseDepth = terrain.get_or("baseDepth", definition.terrain.baseDepth);
                    definition.terrain.ceilingMargin = terrain.get_or("ceilingMargin", definition.terrain.ceilingMargin);
                    definition.terrain.lakes = terrain.get_or("lakes", definition.terrain.lakes);
                }

                sol::optional<int> xzSizeValue = t["xzSize"];
                if (xzSizeValue) definition.xzSize = xzSizeValue.value();

                sol::optional<int> seaLevelValue = t["seaLevel"];
                if (seaLevelValue) definition.seaLevel = seaLevelValue.value();

                sol::optional<bool> ceilingValue = t["hasCeiling"];
                if (ceilingValue) definition.hasCeiling = ceilingValue.value();

                sol::optional<bool> ultraWarmValue = t["ultraWarm"];
                if (ultraWarmValue) definition.ultraWarm = ultraWarmValue.value();

                sol::optional<bool> naturalValue = t["natural"];
                if (naturalValue) definition.natural = naturalValue.value();

                sol::optional<bool> groundValue = t["hasGround"];
                if (groundValue) definition.hasGround = groundValue.value();

                sol::optional<sol::object> fogColourValue = t["fogColor"];
                if (fogColourValue && fogColourValue->valid())
                {
                    if (fogColourValue->get_type() == sol::type::number)
                    {
                        definition.fogColor = static_cast<unsigned int>(fogColourValue->as<double>()) & 0xffffffu;
                    }
                    else if (fogColourValue->get_type() == sol::type::string)
                    {
                        std::string text = fogColourValue->as<std::string>();
                        if (!text.empty() && text[0] == '#') text.erase(0, 1);
                        if (!text.empty()) definition.fogColor = static_cast<unsigned int>(strtol(text.c_str(), nullptr, 16)) & 0xffffffu;
                    }
                }

                sol::optional<bool> foggyValue = t["isFoggy"];
                if (foggyValue) definition.isFoggy = foggyValue.value();

                sol::optional<double> cloudHeightValue = t["cloudHeight"];
                if (cloudHeightValue) definition.cloudHeight = static_cast<float>(cloudHeightValue.value());

                sol::optional<double> ambientLightValue = t["ambientLight"];
                if (ambientLightValue)
                {
                    const float ambient = static_cast<float>(ambientLightValue.value());
                    definition.ambientLight = ambient < 0.0f ? 0.0f : (ambient > 1.0f ? 1.0f : ambient);
                }

                sol::optional<bool> respawnValue = t["mayRespawn"];
                if (respawnValue) definition.mayRespawn = respawnValue.value();

                sol::optional<sol::object> spawnValue = t["spawn"];
                if (spawnValue && spawnValue->valid() && spawnValue->is<sol::table>())
                {
                    sol::table spawn = spawnValue->as<sol::table>();
                    definition.spawnX = spawn.get_or(1, definition.spawnX);
                    definition.spawnY = spawn.get_or(2, definition.spawnY);
                    definition.spawnZ = spawn.get_or(3, definition.spawnZ);
                }
            }
            return DimensionRegistry::registerDimension(definition);
        });

        lua->set_function("registerPortal", [](sol::this_environment env, const std::string &portalId, sol::optional<sol::object> options) -> bool
        {
            sol::environment& modEnv = env;
            std::string modId = modEnv["modId"];

            PortalDefinition definition;
            definition.modId = modId;
            definition.portalId = portalId;

            if (options.has_value() && options->valid() && options->is<sol::table>())
            {
                sol::table t = options->as<sol::table>();

                definition.block = t.get_or<std::string>("block", definition.block);
                definition.to = t.get_or<std::string>("to", definition.to);
                definition.from = t.get_or<std::string>("from", definition.from);
                definition.bidirectional = t.get_or("bidirectional", definition.bidirectional);
                definition.cooldown = t.get_or("cooldown", definition.cooldown);
                definition.frame = t.get_or<std::string>("frame", definition.frame);
            }
            return PortalRegistry::registerPortal(definition);
        });
    }
}

void LuaBindings::bindServerEvents(sol::state& lua) {
    lua["GameMode"] = sol::table(lua, sol::create);
    lua["GameMode"]["NOT_SET"]   = 0;
    lua["GameMode"]["SURVIVAL"]  = 0;
    lua["GameMode"]["CREATIVE"]  = 1;
    lua["GameMode"]["ADVENTURE"] = 2;

    lua.new_usertype<PlayerBlockBreakEvent>("PlayerBlockBreakEvent",
        "player", &PlayerBlockBreakEvent::player,
        "block", &PlayerBlockBreakEvent::block,
        sol::base_classes, sol::bases<CancellableRubyEvent, RubyEvent>()
    );

    lua.new_usertype<PlayerBlockPlaceEvent>("PlayerBlockPlaceEvent",
        "player", &PlayerBlockPlaceEvent::player,
        "block", &PlayerBlockPlaceEvent::block,
        sol::base_classes, sol::bases<CancellableRubyEvent, RubyEvent>()
    );

    lua.new_usertype<BlockTickEvent>("BlockTickEvent",
        "level", &BlockTickEvent::level,
        "block", &BlockTickEvent::block,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<BlockUseEvent>("BlockUseEvent",
        "level", &BlockUseEvent::level,
        "block", &BlockUseEvent::block,
        "player", &BlockUseEvent::player,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<PlayerHurtEvent>("PlayerHurtEvent",
        "player", &PlayerHurtEvent::player,
        "level", &PlayerHurtEvent::level,
        "damageSource", &PlayerHurtEvent::dmgSrc,
        "damage", &PlayerHurtEvent::dmg,
        sol::base_classes, sol::bases<RubyEvent, CancellableRubyEvent>()
    );

    lua.new_usertype<ItemCompleteUseEvent>("ItemConsumeEvent",
        "item", &ItemCompleteUseEvent::item,
        "player", &ItemCompleteUseEvent::player,
        "itemId", &ItemCompleteUseEvent::itemId,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<ItemInteractEvent>("ItemInteractEvent",
        "item", &ItemInteractEvent::item,
        "level", &ItemInteractEvent::level,
        "player", &ItemInteractEvent::player,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<ItemTickEvent>("ItemTickEvent",
        "item", &ItemTickEvent::item,
        "level", &ItemTickEvent::level,
        "player", &ItemTickEvent::player,
        "slot", &ItemTickEvent::slot,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<ItemInteractEntityEvent>("ItemInteractEntityEvent",
        "item", &ItemInteractEntityEvent::item,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<PlayerConnectionEvent>("PlayerConnectionEvent",
        "player", &PlayerConnectionEvent::player,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<PlayerJoinEvent>("PlayerJoinEvent",
        "player", &PlayerJoinEvent::player,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<PlayerFlightStartedEvent>("PlayerFlightStartedEvent",
        "player", &PlayerFlightStartedEvent::player,
        sol::base_classes, sol::bases<RubyEvent>()
    );

    lua.new_usertype<PlayerFlightEndedEvent>("PlayerFlightEndedEvent",
        "player", &PlayerFlightEndedEvent::player,
        sol::base_classes, sol::bases<RubyEvent>()
    );
    LuaBindings::bindServerUsertypes(lua);
}

void LuaBindings::bindServerUsertypes(sol::state& lua) {
    //class bindings
    //TODO: organize this
    lua.new_usertype<Inventory>("Inventory",
        "setItem", [](Inventory& inv, const int slot, int count, const std::string& identifier, sol::this_state state) {
            IDMapping::MappedItem mapping = IDMapping::get()->getID(identifier);
            if (mapping.id == 0 && identifier != "minecraft:air") {
                RubyUtils::LuaException(state, "Identifier " + identifier + " does not exist");
                return;
            }
            if (Item::items[mapping.id] == nullptr) {
                RubyUtils::LuaException(state, "Item id " + std::to_string(mapping.id) + " is null in Item::items");
                return;
            }
            if (count <= 0) {
                RubyUtils::LuaException(state, "Item count is zero");
                return;
            }

            inv.setItem(slot, std::make_shared<ItemInstance>(mapping.id, count, mapping.aux));
        },
        "getItem", [](Inventory& inv, const int slot) {
            return inv.getItem(slot);
        },
        "clear", [](Inventory& inv) {
            inv.clearInventory(-1, -1);
        },
        "getArmorItem", [](Inventory& inv, const int slot) -> std::shared_ptr<ItemInstance> { //TODO: add setArmorItem, setAccessoryItem, setOffHandItem
            if ((slot - 36) >= 0 && (slot - 36) <= 3) {
                return inv.armor[slot-36];
            }
            return nullptr;
        },
        "isInAccessory", [](Inventory& inv, ItemInstance* item) {
            return inv.inAccessory(item);
        },
        "getAccessoryItem", [](Inventory& inv, const int slot) -> std::shared_ptr<ItemInstance> {
            if ((slot - 41) >= 1 && (slot - 41) <= 3) {
                return inv.aether[slot-41];
            }
            return nullptr;
        },
        "getOffhandItem", [](Inventory& inv) -> shared_ptr<ItemInstance> {
            return inv.aether[0];
        }
    );

    lua.new_usertype<ItemInstance>("ItemInstance",
        "getHoverName", [](ItemInstance& item) {
            return item.getHoverName();
        },
        "setHoverName", [](ItemInstance& item, std::string name) {
            item.setHoverName(RubyUtils::toWString(name));
        },
        "resetHoverName", &ItemInstance::resetHoverName,
        "isStackable", &ItemInstance::isStackable,
        "isEnchanted", &ItemInstance::isEnchanted,
        "isDamaged", &ItemInstance::isDamaged,
        "damageValue", &ItemInstance::getDamageValue,
        "maxDamage", &ItemInstance::getMaxDamage,
        "getAmount", &ItemInstance::count,
        "setAmount", [](ItemInstance& item, int amount) {
            item.count = amount;
        },
        "id", &ItemInstance::id,
        "hasTag", [](ItemInstance& item) {
            return item.getTag() != nullptr;
        },
        "getTag", [](ItemInstance& item) {
            return item.getTag();
        },
        "setTag", [](ItemInstance& item, CompoundTag& tag) {
            item.setTag(dynamic_cast<CompoundTag *>(tag.copy()));
        }
    );

    lua.new_usertype<ServerPlayerGameMode>("ServerPlayerGameMode",
        "isSurvival", sol::property(&ServerPlayerGameMode::isSurvival),
        "isCreative", sol::property(&ServerPlayerGameMode::isCreative)
    );

    lua.new_usertype<MinecraftServer>("MinecraftServer",
        "getCommandDispatcher", &MinecraftServer::getCommandDispatcher,
        "getPlayers", [](MinecraftServer* server) -> std::vector<std::shared_ptr<ServerPlayer>>& {
            return server->getPlayers()->players;
        }
    );

    lua.new_usertype<CommandSender>("CommandSender", "hasPermission", &CommandSender::hasPermission
    );

    lua.new_usertype<Player>("Player",
        "getPos", &Player::getPos,
        "setPos", sol::resolve<void(double, double, double)>(&Player::setPos),
        "abilities", &Player::abilities,
        "changeDimension", &Player::changeDimension,
        "sendMessage", [](Player& p, const std::string& message) {
            std::wstring wmessage(message.begin(), message.end());
            p.sendMessage(wmessage);
        },
        "level", &Player::level,
        sol::base_classes, sol::bases<CommandSender, LivingEntity, Entity>()
    );

    lua.new_usertype<ServerPlayer>("ServerPlayer",
        "getHeldItem", &ServerPlayer::getCarriedItem,
        "setData", [](sol::this_environment env, ServerPlayer& player, const std::string &key, sol::object value, sol::this_state state) -> bool {
            sol::environment& modEnv = env;
            std::string modId = modEnv["modId"];
            if (modId.empty()) return false;
            ModStore::Get().setPlayerData(modId, RubyPaths::toNarrow(player.name), key, value, state);
            return true;
        },
        "getData", [](sol::this_environment env, ServerPlayer& player, const std::string &key, sol::this_state state) -> sol::object {
            sol::environment& modEnv = env;
            std::string modId = modEnv["modId"];
            if (modId.empty()) return sol::lua_nil_t{};
            return ModStore::Get().getPlayerData(modId, RubyPaths::toNarrow(player.name), key, state);
        },
        "setFoodLevel", [](ServerPlayer& player, int food) {
            player.getFoodData()->setFoodLevel(food);
        },
        "feed", [](ServerPlayer& player, int food, double modifier) {
            player.getFoodData()->eat(food,modifier);
        },
        "setCanFly", [](ServerPlayer& player, bool toggle) {
            // Toggles the PERMISSION to fly
            unsigned int val = toggle == true ? 1 : 0;
            player.setPlayerGamePrivilege(Player::EPlayerGamePrivileges::ePlayerGamePrivilege_CanFly,val);
            player.abilities.mayfly = toggle;
            if (player.connection == nullptr) {
                Loader::_debugPrint("setCanFly: " + RubyPaths::toNarrow(player.name) + " has no connection yet, abilities not sent");
                return;
            }
            std::shared_ptr<PlayerAbilitiesPacket> pkt =
                std::make_shared<PlayerAbilitiesPacket>(&player.abilities);
            player.connection->send(pkt);
        },
        "setFly", [](ServerPlayer& player, bool toggle) {
            // Toggles the flight state (must implicitly toggle the permission if starting flight aswell!)
            if (toggle) player.abilities.mayfly = toggle; // If we are disabling flight; do not remove toggle. That is the job of toggleFlightAllowed
            player.abilities.flying = toggle;
            if (player.connection == nullptr) {
                Loader::_debugPrint("setFly: " + RubyPaths::toNarrow(player.name) + " has no connection yet, abilities not sent");
                return;
            }
            std::shared_ptr<PlayerAbilitiesPacket> pkt =
                std::make_shared<PlayerAbilitiesPacket>(&player.abilities);
            player.connection->send(pkt);
        },
        "canFly", [](ServerPlayer& player) {
            return player.abilities.mayfly;
        },
        "getViewDistance", [](ServerPlayer& player) {
            return player.getViewDistance();
        },
        "displayName", &ServerPlayer::m_displayName,
        "experience",  &ServerPlayer::experienceProgress,
        "flySpeed", sol::property([](ServerPlayer& p) { return p.abilities.getFlyingSpeed(); }),
        "expLevel", &ServerPlayer::experienceLevel,
        "name", &ServerPlayer::name,
        "walkSpeed", sol::property([](ServerPlayer& p) { return p.abilities.getWalkingSpeed(); }),
        "giveExp", [](ServerPlayer& player, float amount) {
            player.experienceProgress += amount;
        },
        "giveExpLevels", [](ServerPlayer& player, int amount) {
            player.experienceLevel += amount;
        },
        "setExp", [](ServerPlayer& player, float amount) {
            player.experienceProgress = amount;
        },
        "setLevel", [](ServerPlayer& player, int amount) {
            player.experienceLevel = amount;
        },
        "gamemode", &ServerPlayer::gameMode,
        "inventory", &ServerPlayer::inventory,
        "setGameMode", [](ServerPlayer& player, int gameTypeId) {
            if (GameType* type = GameType::byId(gameTypeId)) player.setGameMode(type);
        },

        "destroyBlock", [](ServerPlayer& p, sol::object target, sol::this_state state) {
            if (target.is<LuaVec3>()) {
                auto vec3 = target.as<LuaVec3>();
                if (p.level->getTile(vec3.x,vec3.y,vec3.z) == 0) return;
                p.gameMode->destroyBlock(vec3.x, vec3.y, vec3.z);
            }else {
                RubyUtils::LuaException(state, "Not a valid Vec3 object");
            }
        },
        sol::base_classes, sol::bases<Player, CommandSender, LivingEntity, Entity>()
    );

    lua.new_usertype<LivingEntity>("LivingEntity",
        "getHealth", [](LivingEntity& entity) {
            return entity.getHealth();
        },
        "setHealth", [](LivingEntity& entity, int health) {
            entity.setHealth(health);
        },
        "heal", [](LivingEntity& entity, int health) {
            entity.heal(health);
        },
        "addEffect", [](LivingEntity& entity, int effectId, int durationTicks, int amplifier) {
            entity.addEffect(new MobEffectInstance(effectId, durationTicks, amplifier));
        },
        "hasEffect", [](LivingEntity& entity, int effectId) {
            for (MobEffectInstance* effect : *entity.getActiveEffects()) {
                if (effect == nullptr) continue;
                if (effect->getId() == effectId) {
                    return true;
                }
            }
            return false;
        },
        "teleport", [](LivingEntity& entity, sol::object target, sol::this_state state) {
            if (target.is<LuaVec3>()) {
                auto vec3 = target.as<LuaVec3>();
                entity.teleportTo(vec3.x, vec3.y, vec3.z);
            }else {
                RubyUtils::LuaException(state, "Not a valid Vec3 object");
            }
        },
        "setOnFire", [](LivingEntity& entity, int duration) {
            entity.setOnFire(duration);
        },
        "swing", [](LivingEntity& entity) {
            entity.swing();
        },
        sol::base_classes, sol::bases<Entity>()
    );

    lua.new_usertype<Entity>("Entity",
        "castToItem", [](Entity& e) -> shared_ptr<ItemEntity> {
            return dynamic_pointer_cast<ItemEntity>(e.shared_from_this());
        },
        "castToPlayer", [](Entity& e) -> shared_ptr<Player> {
            return dynamic_pointer_cast<Player>(e.shared_from_this());
        },
        "castToLivingEntity", [](Entity& e) -> shared_ptr<LivingEntity> {
            return dynamic_pointer_cast<LivingEntity>(e.shared_from_this());
        },
        "pos", sol::property([](Entity& entity) { return LuaVec3(entity.x, entity.y, entity.z); }),
        "getDisplayName", &Entity::getDisplayName,
        "setDelta", [](Entity& ent, LuaVec3& delta) {
            ent.xd = delta.x;
            ent.yd = delta.y;
            ent.zd = delta.z;
        },
        "getDelta", [](Entity& ent) -> LuaVec3 {
            return LuaVec3(ent.xd, ent.yd, ent.zd);
        },
        "getLookAngle", [](Entity& ent) -> LuaVec3 {
            auto look = ent.getLookAngle();
            return LuaVec3(look->x, look->y, look->z);
        }
    );

    lua.new_usertype<CommandDispatcher>("CommandDispatcher",
        "performCommand", &CommandDispatcher::performCommand
    );

    lua.new_usertype<ServerLevel>("ServerLevel",
        "getBlocksAndData", &ServerLevel::getBlocksAndData,
        "setBlocksAndData", &ServerLevel::setBlocksAndData,
        "getServer", &ServerLevel::getServer,
        "isClientside", &ServerLevel::isClientSide,
        "getTile", &ServerLevel::getTile,
        "hasChunkAt", &ServerLevel::hasChunkAt,
        sol::base_classes, sol::bases<Level>()
    );

    lua.new_usertype<DamageSource>("DamageSource",
       "getDirectEntity", &DamageSource::getDirectEntity,
       "getEntity", &DamageSource::getEntity,
       "isBypassArmor", &DamageSource::isBypassArmor,
       "isBypassInvulerability", &DamageSource::isBypassInvul,
       "isBypassInvul", &DamageSource::isBypassInvul, //for lazy
       "isCritical", &DamageSource::isCritical,
       "isExplosion", &DamageSource::isExplosion,
       "isFire", &DamageSource::isFire,
       "isMagic", &DamageSource::isMagic,
       "isProjectile", &DamageSource::isProjectile,
       "scalesWithDifficulty", &DamageSource::scalesWithDifficulty
   );

    lua.new_usertype<Level>("Level",
        "setBlockIdAndAux", &Level::setTileAndData,
        "getBlockId", &Level::getTile,
        "setBlockAux", &Level::setData,
        "getBlockAux", &Level::getData,
        "setBlock", sol::overload(
            [](Level& lvl, int x, int y, int z, LuaBlock* blk ) {
                lvl.setTileAndData(x, y, z, blk->id, blk->aux, 3);
            },
            [](Level& lvl, const LuaVec3 * pos, LuaBlock* blk) {
                lvl.setTileAndData(pos->x, pos->y, pos->z, blk->id, blk->aux, 3);
            },
            [](Level& lvl, LuaBlock* blk) {
                lvl.setTileAndData(blk->pos.x, blk->pos.y, blk->pos.z, blk->id, blk->aux, 3);
            }
        ),
        "getBlock", sol::overload(
            [](Level& lvl, int x, int y, int z) {
                return makeLuaBlock(LuaVec3(x, y, z), lvl.getTile(x, y, z), lvl.getData(x, y, z));
            },
            [](Level& lvl, const LuaVec3 * pos) {
                return makeLuaBlock(*pos, lvl.getTile(pos->x, pos->y, pos->z), lvl.getData(pos->x, pos->y, pos->z));
            }
        ),
        "getClosestEntityOfClass", sol::overload(
            [](Level& lvl, LuaVec3* vec1, LuaVec3* vec2, int entityClass, LivingEntity* ent) {
                shared_ptr<Entity> entityPtr = static_pointer_cast<Entity>(ent->shared_from_this());
                switch (entityClass) {
                    case 0: return lvl.getClosestEntityOfClass(typeid(ItemEntity), AABB::newTemp(vec1->x, vec1->y, vec1->z, vec2->x, vec2->y, vec2->z), entityPtr);
                    case 1: return lvl.getClosestEntityOfClass(typeid(Player), AABB::newTemp(vec1->x, vec1->y, vec1->z, vec2->x, vec2->y, vec2->z), entityPtr);
                    default: return lvl.getClosestEntityOfClass(typeid(Player), AABB::newTemp(vec1->x, vec1->y, vec1->z, vec2->x, vec2->y, vec2->z), entityPtr);
                }
            },
            [](Level& lvl, const int x1, const int y1, const int z1, const int x2, const int y2, const int z2, int entityClass, LivingEntity* ent) {
                shared_ptr<Entity> entityPtr = static_pointer_cast<Entity>(ent->shared_from_this());
                switch (entityClass) {
                    case 0: return lvl.getClosestEntityOfClass(typeid(ItemEntity), AABB::newTemp(x1, y1, z1, x2, y2, z2), entityPtr);
                    case 1: return lvl.getClosestEntityOfClass(typeid(Player), AABB::newTemp(x1, y1, z1, x2, y2, z2), entityPtr);
                    default: return lvl.getClosestEntityOfClass(typeid(Player), AABB::newTemp(x1, y1, z1, x2, y2, z2), entityPtr);
                }
            }
        ),
        "strikeLightning", [](Level& lvl, double x, double y, double z) {
            return lvl.addGlobalEntity(std::make_shared<LightningBolt>(&lvl, x, y, z));
        }
    );

    lua.new_usertype<ItemEntity>("ItemEntity",
        "getItem", &ItemEntity::getItem
    );

    lua.new_usertype<Tile>("Tile",
        "getAABB", &Tile::getAABB
    );

    lua.set_function("getIdFromString", [](sol::this_environment env, const std::string& id) {
        return IDMapping::get()->getID(id).id;
    });
}

void LuaBindings::bindServerFunctions(sol::state& lua, MinecraftServer* server) {
    lua["server"] = server;
    Loader *loader = rubyLoader();
    if (loader != nullptr)
    {
        loader->m_commandRegistry.init(server);
        lua.set_function("registerCommand", [loader](const std::string &name, int permissionLevel, sol::protected_function handler) -> int {
            return loader->m_commandRegistry.registerCommand(name, permissionLevel, std::move(handler));
        });

        lua.set_function("runCommand", [loader](sol::object sender, const std::string &name, sol::variadic_args args) -> bool {
            std::vector<std::string> argv = variadicArgsToStrings(args);
            if (argv.size() != args.size()) return false;
            ServerPlayer *player = sender.is<ServerPlayer>() ? sender.as<ServerPlayer *>() : nullptr;
            return loader->m_commandRegistry.performCommand(name, player, argv);
        });
    }

    lua.new_enum<EGameCommand>("EGameCommand", {
            {"COUNT", eGameCommand_COUNT},
            {"EnchantItem", EGameCommand::eGameCommand_EnchantItem},
            {"Experience", EGameCommand::eGameCommand_Experience},
            {"GameMode", EGameCommand::eGameCommand_GameMode},
            {"Give", EGameCommand::eGameCommand_Give},
            {"Kill", EGameCommand::eGameCommand_Kill},
            {"Teleport", EGameCommand::eGameCommand_Teleport},
            {"Time", EGameCommand::eGameCommand_Time},
            {"ToggleDownfall", EGameCommand::eGameCommand_ToggleDownfall}
        }
    );

    lua.new_enum("EntityClass",
        "Item", 0,
        "Player", 1
    );
}

void LuaBindings::bindClientFunctions(sol::state& lua) {
    LuaBindings::bindStartupFunctions(lua);
}

void LuaBindings::bindStartupFunctions(sol::state& lua) {
    lua.new_enum<EBaseItem>("EBaseItem", {
        {"Default", EBaseItem::Default},
        {"Food", EBaseItem::Food},
        {"Hoe", EBaseItem::Hoe},
        {"Weapon", EBaseItem::Weapon},
        {"Pickaxe", EBaseItem::Pickaxe},
        {"Hatchet", EBaseItem::Hatchet},
        {"Shovel", EBaseItem::Shovel},
        {"Helmet", EBaseItem::Helmet},
        {"Chestplate", EBaseItem::Chestplate},
        {"Leggings", EBaseItem::Leggings},
        {"Boots", EBaseItem::Boots},
        {"Ingot", EBaseItem::Ingot},
        {"Food_Fruit", EBaseItem::Food_Fruit},
        {"Food_Bread", EBaseItem::Food_Bread},
        {"Throwable", EBaseItem::Throwable}
    });

    lua.new_enum<EArmorMaterial>("EArmorMaterial", {
        {"Cloth", ArmorMaterial_Cloth},
        {"Chain", ArmorMaterial_Chain},
        {"Iron", ArmorMaterial_Iron},
        {"Gold", ArmorMaterial_Gold},
        {"Diamond", ArmorMaterial_Diamond},
        {"Nethanium", ArmorMaterial_Nethanium},
        {"Endorium", ArmorMaterial_Endorium},
        {"Zanite", ArmorMaterial_Zanite},
        {"Gravitite", ArmorMaterial_Gravitite}
    });

    lua.new_enum<EItemTier>("EItemTier", {
        {"Wood", ItemTier_Wood},
        {"Stone", ItemTier_Stone},
        {"Iron", ItemTier_Iron},
        {"Diamond", ItemTier_Diamond},
        {"Gold", ItemTier_Gold},
        {"Nethanium", ItemTier_Nethanium},
        {"Endorium", ItemTier_Endorium},
        {"Zanite", ItemTier_Zanite},
        {"Gravitite", ItemTier_Gravitite},
        {"Vampire", ItemTier_Vampire},
        {"Valkyrie", ItemTier_Valkyrie},
        {"Aphalaf", ItemTier_Aphalaf},
        {"Nusa", ItemTier_Nusa}
    });

    lua.new_enum<UseAnim>("EUseAnim", {
        {"None", UseAnim_none},
        {"Eat", UseAnim_eat},
        {"Drink", UseAnim_drink},
        {"Block", UseAnim_block},
        {"Bow", UseAnim_bow},
    });

    lua.new_enum<EItemMaterial>("EItemMaterial", {
        {"Undefined", ItemMaterial_Undefined},
        {"Wood",      ItemMaterial_Wood},
        {"Stone",     ItemMaterial_Stone},
        {"Iron",      ItemMaterial_Iron},
        {"Gold",      ItemMaterial_Gold},
        {"Diamond",   ItemMaterial_Diamond},
        {"Cloth",     ItemMaterial_Cloth},
        {"Chain",     ItemMaterial_Chain},
        {"Lapis",     ItemMaterial_Lapis},
        {"Redstone",  ItemMaterial_Redstone},
        {"Coal",      ItemMaterial_Coal},
        {"Emerald",   ItemMaterial_Emerald},
        {"Quartz",    ItemMaterial_Quartz},
        {"Glass",     ItemMaterial_Glass},
        {"Sand",      ItemMaterial_Sand},
        {"Brick",     ItemMaterial_Brick},
        {"Clay",      ItemMaterial_Clay},
        {"Snow",      ItemMaterial_Snow},
        {"Ice",       ItemMaterial_Ice},
        {"Glowstone", ItemMaterial_Glowstone},
        {"Stick",     ItemMaterial_Stick},
        {"Paper",     ItemMaterial_Paper},
        {"Apple",     ItemMaterial_Apple},
        {"Nethanium", ItemMaterial_Nethanium},
        {"Endorium",  ItemMaterial_Endorium},
        {"Zanite",    ItemMaterial_Zanite},
        {"Gravitite", ItemMaterial_Gravitite},
        {"Aphal",     ItemMaterial_Aphal},
        {"Nusa",      ItemMaterial_Nusa}
    });

    lua.new_usertype<ItemDefinition>("ItemDefinition",
        sol::constructors<ItemDefinition(sol::table)>(),
        "type", &ItemDefinition::type,
        "nutrition", &ItemDefinition::nutrition,
        "saturationMod", &ItemDefinition::saturationMod,
        "isMeat", &ItemDefinition::isMeat,
        "canAlwaysEat", &ItemDefinition::canAlwaysEat,
        "tier", &ItemDefinition::tier,
        "armorMaterial", &ItemDefinition::armorMaterial,
        "armorSet", &ItemDefinition::armorSet,
        "material", &ItemDefinition::material,
        "fireImmune", &ItemDefinition::fireImmune,
        "blastImmune", &ItemDefinition::blastImmune
    );

    lua.new_usertype<Item::Tier>("Tier",
        sol::constructors<Item::Tier(int,int,double,int,int)>(),
        "getUses", &Item::Tier::getUses,
        "getLevel", &Item::Tier::getLevel
    );

    lua.set_function("registerItem", [](sol::this_environment env,const std::string& id, const std::string& name, const std::string& texturePath, const ItemDefinition& def) {
        sol::environment& modEnv = env;
        std::string envPath = modEnv["pathName"];
        std::string modId = modEnv["modId"];
        std::wstring path = std::wstring(envPath.begin(), envPath.end());
        return ItemRegistry::registerItem(path, id, name, modId, def, texturePath);
    });

    lua.new_enum<EBlockTool>("EBlockTool", {
        {"None", BlockTool_None},
        {"Pickaxe", BlockTool_Pickaxe},
        {"Hatchet", BlockTool_Hatchet},
        {"Shovel", BlockTool_Shovel},
        {"Hoe", BlockTool_Hoe}
    });

    lua.new_usertype<BlockDefinition>("BlockDefinition",
        sol::constructors<BlockDefinition(sol::table)>(),
        "hardness", &BlockDefinition::hardness,
        "resistance", &BlockDefinition::resistance,
        "tool", &BlockDefinition::tool,
        "shape", &BlockDefinition::shape
    );

    lua.set_function("registerBlock", [](sol::this_environment env,const std::string& id, const std::string& name, const std::string& texturePath, sol::optional<sol::object> definition, sol::this_state state) {
        sol::environment& modEnv = env;
        std::string envPath = modEnv["pathName"];
        std::string modId = modEnv["modId"];
        std::wstring path = std::wstring(envPath.begin(), envPath.end());

        BlockDefinition def;
        if (definition && definition->valid()) {
            if (definition->is<BlockDefinition>()) {
                def = definition->as<BlockDefinition>();
            } else if (definition->is<sol::table>()) {
                def = BlockDefinition(definition->as<sol::table>());
            } else if (definition->get_type() != sol::type::nil) {
                RubyUtils::LuaException(state, "registerBlock: the block definition must be a table or a BlockDefinition");
                return -1;
            }
        }

        int registeredBlock = BlockRegistry::registerBlock(path, id, name, modId, texturePath, def);
        if (registeredBlock == -1) {
            RubyUtils::LuaException(state, "The block registry limit has been reached, can't register more than " + std::to_string(BlockRegistry::maxBlockCount()) + " custom blocks");
            return -1;
        }
        return registeredBlock;
    });

    lua.set_function("registerSapling", [](sol::this_environment env, const std::string &saplingId, const std::string &name, const std::string &texturePath, sol::optional<sol::object> options, sol::this_state state) -> int {
        sol::environment& modEnv = env;
        std::string modId = modEnv["modId"];
        std::string envPath = modEnv["pathName"];
        std::wstring path = std::wstring(envPath.begin(), envPath.end());

        std::string shape = "oak", trunk, leaves, feature;
        int height = 0;
        if (options.has_value() && options->valid() && options->is<sol::table>())
        {
            sol::table t = options->as<sol::table>();

            sol::optional<std::string> shapeValue = t["shape"];
            if (shapeValue && !shapeValue.value().empty()) shape = shapeValue.value();

            sol::optional<std::string> trunkValue = t["trunk"];
            if (trunkValue && !trunkValue.value().empty()) trunk = trunkValue.value();

            sol::optional<std::string> leavesValue = t["leaves"];
            if (leavesValue && !leavesValue.value().empty()) leaves = leavesValue.value();

            sol::optional<int> heightValue = t["height"];
            if (heightValue && heightValue.value() > 0) height = heightValue.value();

            sol::optional<std::string> featureValue = t["feature"];
            if (featureValue && !featureValue.value().empty()) feature = featureValue.value();
        }

        int registered = SaplingRegistry::registerSapling(modId, saplingId, name, path, texturePath, shape, trunk, leaves, height, feature);
        if (registered == -1) {
            RubyUtils::LuaException(state, "registerSapling: failed to register '" + saplingId + "' (bad shape, unknown trunk/leaves block, or the block registry limit was reached)");
            return -1;
        }
        return registered;
    });

    lua.set_function("registerPlant", [](sol::this_environment env, const std::string &plantId, const std::string &name, const std::string &texturePath, sol::optional<sol::object> options, sol::this_state state) -> int {
        sol::environment& modEnv = env;
        std::string modId = modEnv["modId"];
        std::string envPath = modEnv["pathName"];

        PlantDefinition definition;
        definition.modId = modId;
        definition.plantId = plantId;
        definition.name = name.empty() ? plantId : name;
        definition.modPath = std::wstring(envPath.begin(), envPath.end());
        definition.texturePath = texturePath;

        if (options.has_value() && options->valid() && options->is<sol::table>())
        {
            sol::table t = options->as<sol::table>();

            sol::optional<sol::object> soilValue = t["soil"];
            if (soilValue && soilValue->valid())
            {
                if (!luaStringArrayToVector(soilValue.value(), definition.soil, "registerPlant: soil")) return -1;
            }

            sol::optional<std::string> dropValue = t["drop"];
            if (dropValue) definition.drop = dropValue.value();

            sol::optional<bool> dropNothingValue = t["dropNothing"];
            if (dropNothingValue) definition.dropNothing = dropNothingValue.value();
            if (definition.drop == "nothing") definition.dropNothing = true;
        }

        int registered = PlantRegistry::registerPlant(definition);
        if (registered == -1) {
            RubyUtils::LuaException(state, "registerPlant: failed to register '" + plantId + "' (the block registry limit was reached)");
            return -1;
        }
        return registered;
    });

    lua.new_enum<RecipeRegistry::Group>("ERecipeGroup", {
        {"Structure",  Recipy::eGroupType_Structure},
        {"Tool",       Recipy::eGroupType_Tool},
        {"Food",       Recipy::eGroupType_Food},
        {"Armour",     Recipy::eGroupType_Armour},
        {"Mechanism",  Recipy::eGroupType_Mechanism},
        {"Transport",  Recipy::eGroupType_Transport},
        {"Decoration", Recipy::eGroupType_Decoration}
    });
	lua.set_function("registerShapedRecipe", [](sol::this_environment env, const std::string &recipeId, sol::object pattern, sol::object key, const std::string &result, sol::optional<sol::object> options) -> bool
	{
		std::vector<std::string> patternList;
		std::map<std::string, std::string> keyMap;
		if (!luaStringArrayToVector(pattern, patternList, "registerShapedRecipe: pattern")) return false;
		if (patternList.empty())
		{
			return false;
		}
		if (!luaTableToStringMap(key, keyMap, "registerShapedRecipe: key")) return false;

		sol::environment& modEnv = env;
		std::string modId = modEnv["modId"];

		int count = 1;
		int aux = -1;
		RecipeRegistry::Group group = Recipy::eGroupType_Decoration;
		if (options.has_value()) readRecipeOptions(options.value(), count, aux, group);

		return RecipeRegistry::registerShaped(modId, recipeId, patternList, keyMap, result, count, aux, group);
	});
	lua.set_function("registerShapelessRecipe", [](sol::this_environment env, const std::string &recipeId, sol::object ingredients, const std::string &result, sol::optional<sol::object> options) -> bool
	{
		std::vector<std::string> ingredientList;
		if (!luaStringArrayToVector(ingredients, ingredientList, "registerShapelessRecipe: ingredients")) return false;
		if (ingredientList.empty())
		{
			return false;
		}

		sol::environment& modEnv = env;
		std::string modId = modEnv["modId"];

		int count = 1;
		int aux = -1;
		RecipeRegistry::Group group = Recipy::eGroupType_Decoration;
		if (options.has_value()) readRecipeOptions(options.value(), count, aux, group);

		return RecipeRegistry::registerShapeless(modId, recipeId, ingredientList, result, count, aux, group);
	});

    lua.set_function("registerSmeltingRecipe", [](sol::this_environment env, const std::string &recipeId, const std::string &input, const std::string &result, sol::optional<sol::object> options) -> bool
    {
        sol::environment& modEnv = env;
        std::string modId = modEnv["modId"];

        int count = 1;
        float xp = 0.0f;
        if (options.has_value() && options->valid() && options->is<sol::table>())
        {
            sol::table table = options->as<sol::table>();

            sol::optional<int> countValue = table["count"];
            if (countValue && countValue.value() > 0) count = countValue.value();

            sol::optional<float> xpValue = table["xp"];
            if (xpValue && xpValue.value() >= 0.0f) xp = xpValue.value();
        }
        return RecipeRegistry::registerSmelting(modId, recipeId, input, result, count, xp);
    });

    lua.set_function("registerItemTier", [](sol::this_environment env, const std::string &tierId, sol::optional<sol::object> options) -> int
    {
        sol::environment& modEnv = env;
        std::string modId = modEnv["modId"];
        int level = 1, uses = 250, ench = 14;
        float speed = 6.0f, damage = 2.0f;
        if (options.has_value() && options->valid() && options->is<sol::table>())
        {
            sol::table t = options->as<sol::table>();
            sol::optional<int>   lv = t["level"];    if (lv)  level  = lv.value();
            sol::optional<int>   us = t["uses"];     if (us)  uses   = us.value();
            sol::optional<float> sp = t["speed"];    if (sp)  speed  = sp.value();
            sol::optional<float> dm = t["damage"];   if (dm)  damage = dm.value();
            sol::optional<int>   en = t["ench"];     if (en)  ench   = en.value();
        }
        return TierRegistry::registerTier(modId, tierId, level, uses, speed, damage, ench);
    });

    lua.set_function("registerArmorMaterial", [](sol::this_environment env, const std::string &materialId, sol::optional<sol::object> options) -> int
    {
        sol::environment& modEnv = env;
        std::string modId = modEnv["modId"];
        int durabilityMultiplier = 15, head = 2, torso = 6, legs = 5, feet = 2, ench = 10;
        if (options.has_value() && options->valid() && options->is<sol::table>())
        {
            sol::table t = options->as<sol::table>();
            sol::optional<int> dm = t["durabilityMultiplier"]; if (dm) durabilityMultiplier = dm.value();
            sol::optional<int> hp = t["head"];                 if (hp) head = hp.value();
            sol::optional<int> tp = t["torso"];                if (tp) torso = tp.value();
            sol::optional<int> lp = t["legs"];                 if (lp) legs = lp.value();
            sol::optional<int> fp = t["feet"];                 if (fp) feet = fp.value();
            sol::optional<int> en = t["ench"];                 if (en) ench = en.value();
        }
        return ArmorMaterialRegistry::registerMaterial(modId, materialId, durabilityMultiplier, head, torso, legs, feet, ench);
    });
}
