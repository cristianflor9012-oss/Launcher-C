#pragma once

#include "core/NetPlatform.hpp"
#include "world/Block.hpp"
#include "world/World.hpp"

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

class Player;

enum class ProtoFamily : uint8_t {
    V26_4 = 0,   // 26.4-snapshot-7 (1073742169 / 0x40000159)
    V1_21_4 = 1, // 1.21.4 (769)
    V1_21_1 = 2  // 1.21.1 (767)
};

struct ServerEntry {
    std::string name = "Servidor Local";
    std::string address = "127.0.0.1:25565";
    int preferredProtocol = 0; // 0=Auto via Ping, else explicit protocol version

    // Cached live SLPing fields
    bool pinged = false;
    bool online = false;
    std::string motd;
    std::string versionName;
    int protocolVersion = 0;
    int playersOnline = 0;
    int playersMax = 0;
    int latencyMs = -1;
};

struct RemoteEntity {
    int entityId = 0;
    std::string typeName = "player";
    bool isPlayer = true;
    glm::vec3 pos{0.0f};
    glm::vec3 prevPos{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float walkPhase = 0.0f;
};

struct RemoteChunkData {
    int cx = 0;
    int cz = 0;
    std::vector<BlockID> blocks;
    std::vector<uint8_t> metas;
    std::vector<uint8_t> biomes;
};

struct RemoteBlockUpdate {
    glm::ivec3 pos{0};
    BlockID block = Blocks::Air;
    uint8_t meta = 0;
};

struct RemoteMenuSlot {
    std::string itemId;
    int count = 0;
    std::string customName;
};

struct RemoteContainerState {
    bool open = false;
    int windowId = 0;
    int stateId = 0;
    int containerSlotCount = 27;
    std::string title = "Menu";
    std::vector<RemoteMenuSlot> slots;
};

class JavaClient {
public:
    enum class State : uint8_t {
        Disconnected = 0,
        Connecting,
        Login,
        Configuration,
        Play
    };

    void init(const std::filesystem::path& mcDataDir, const BlockRegistry& blocks);
    void shutdown();

    static bool parseHostPort(const std::string& addr, std::string& outHost, uint16_t& outPort);
    static void pingServer(ServerEntry& entry, int timeoutMs = 1200);

    bool connect(const std::string& address, const std::string& username, int explicitProtocol = 0);
    void disconnect(const std::string& reason = "");
    void tick(float dt, World& world, Player& player);

    State state() const { return state_; }
    bool isConnected() const { return state_ == State::Connecting || state_ == State::Login || state_ == State::Configuration || state_ == State::Play; }
    bool inPlay() const { return state_ == State::Play; }
    const std::string& statusText() const { return statusText_; }
    const std::string& lastError() const { return lastError_; }
    ProtoFamily protoFamily() const { return family_; }
    int protocolVersion() const { return protocolVersion_; }
    std::string clientBrand = "vanilla"; // Can be toggled in Options/Multiplayer (vanilla/fabric/forge)

    // Queued outgoing Play actions
    void sendChat(const std::string& msg);
    void sendMovePosRot(double x, double y, double z, float yaw, float pitch, bool onGround);
    void sendPlayerDig(int status, int x, int y, int z, int face, int sequence);
    void sendUseItemOn(int x, int y, int z, int face, float curX, float curY, float curZ, int sequence);
    void sendUseItem(int hand, float yaw, float pitch, int sequence = 0);
    void sendSetCarriedItem(int slot);
    void sendContainerClick(int windowId, int stateId, int slot, int mouseButton, int mode);
    void sendCloseContainer(int windowId);
    void sendClientRespawn();

    // Events drained by Game each frame
    std::vector<std::string> pendingChat;
    bool hasPendingTeleport = false;
    glm::vec3 pendingTeleportPos{0.0f};
    float pendingTeleportYaw = 0.0f;
    float pendingTeleportPitch = 0.0f;
    bool hasPendingDimension = false;
    DimensionID pendingDimension = DimensionID::Overworld;
    bool hasPendingGameMode = false;
    int pendingGameMode = 0; // 0=Survival, 1=Creative, 2=Adventure, 3=Spectator
    bool hasPendingAbilities = false;
    bool pendingAllowFly = false;
    bool pendingFlying = false;
    bool hasPendingVelocity = false;
    glm::vec3 pendingVelocity{0.0f};
    bool hasPendingHealth = false;
    float pendingHealth = 20.0f;
    float pendingFood = 20.0f;
    std::vector<RemoteChunkData> pendingChunks;
    std::vector<glm::ivec2> pendingUnloads;
    std::vector<RemoteBlockUpdate> pendingBlockUpdates;
    bool hasPendingTime = false;
    int64_t pendingWorldTime = 6000;
    bool hasPendingHeldSlot = false;
    int pendingHeldSlot = 0;
    bool hasPendingPlayerInvSync = false;
    std::vector<RemoteMenuSlot> pendingPlayerInvSlots; // 46 vanilla player inventory slots
    bool hasPendingMenuOpen = false;
    bool hasPendingMenuClose = false;
    RemoteContainerState remoteMenu;

    const std::unordered_map<int, RemoteEntity>& remoteEntities() const { return entities_; }
    std::pair<BlockID, uint8_t> mapGlobalState(ProtoFamily fam, int globalId) const;
    int mapLocalBlockToGlobal(ProtoFamily fam, BlockID bid) const;
    std::string mapGlobalItem(ProtoFamily fam, int itemId) const;

    // Helpers exposed for unit/loopback testing
    static std::vector<uint8_t> encodeVarInt(int32_t v);
    static bool decodeVarInt(const uint8_t* data, size_t len, size_t& offset, int32_t& out);
    static void computeOfflineUUID(const std::string& username, uint8_t out16[16]);

private:
    struct StateMapping {
        BlockID block = Blocks::Air;
        uint8_t meta = 0;
    };
    struct DimTypeBounds {
        std::string name;
        int minY = -64;
        int height = 384;
    };

    const BlockRegistry* blocks_ = nullptr;
    std::vector<StateMapping> stateMap26_4_;
    std::vector<StateMapping> stateMap769_;
    std::vector<StateMapping> stateMap767_;
    std::vector<std::string> items26_4_;
    std::vector<std::string> items769_;
    std::vector<std::string> items767_;
    std::vector<std::string> entityTypes26_4_;
    std::vector<DimTypeBounds> dimTypes_;
    std::vector<RemoteMenuSlot> playerContainerCache_;

    SocketHandle sockFd_ = kInvalidSocket;
    State state_ = State::Disconnected;
    ProtoFamily family_ = ProtoFamily::V26_4;
    int protocolVersion_ = 1073742169;
    std::string host_;
    uint16_t port_ = 25565;
    std::string username_ = "Player";
    std::string statusText_;
    std::string lastError_;

    int compressionThreshold_ = -1;
    std::vector<uint8_t> rxBuf_;
    std::vector<uint8_t> txBuf_;
    float connectElapsed_ = 0.0f;
    float moveSendAccum_ = 0.0f;
    int actionSequence_ = 1;
    int playerEntityId_ = 0;
    int chunkMinY_ = -64;
    int chunkHeight_ = 384;

    std::unordered_map<int, RemoteEntity> entities_;

    // Packet IDs resolved for active family_
    struct PacketIds {
        // S->C Play
        int scDisconnect = 32;
        int scKeepAlive = 45;
        int scPing = 62;
        int scLogin = 50;
        int scRespawn = 84;
        int scPlayerPos = 73;
        int scChunkData = 46;
        int scChunkBatchStart = 12;
        int scChunkBatchFin = 11;
        int scForgetChunk = 38;
        int scBlockUpdate = 8;
        int scSectionBlocks = 86;
        int scSystemChat = 124;
        int scPlayerChat = 66;
        int scDisguisedChat = 33;
        int scSetHealth = 106;
        int scSetTime = 115;
        int scStartConfig = 120;
        int scAddEntity = 1;
        int scMoveEntPos = 54;
        int scMoveEntPosRot = 55;
        int scMoveEntRot = 57;
        int scRotateHead = 85;
        int scTeleportEntity = 128;
        int scEntityPosSync = -1;
        int scRemoveEntities = 78;
        int scGameEvent = 39;
        int scAbilities = 65;
        int scEntityMotion = 103;
        int scResourcePackPush = 82;
        int scSetHeldSlot = 107;
        int scOpenScreen = 60;
        int scContainerContent = 18;
        int scContainerSlot = 20;
        int scContainerClose = 17;

        // C->S Play
        int csAcceptTeleport = 0;
        int csChat = 9;
        int csChatCommand = 7;
        int csChunkBatchRec = 11;
        int csConfigAck = 16;
        int csKeepAlive = 28;
        int csMovePosRot = 31;
        int csPlayerAction = 41;
        int csPong = 45;
        int csUseItemOn = 66;
        int csUseItem = 67;
        int csSetCarried = 54;
        int csContainerClick = 18;
        int csContainerClose = 19;
        int csResourcePack = 50;
        int csClientCommand = 12;
    } ids_;

    void selectProtocolFamily(int protoVer);
    void loadBlockTable(const std::filesystem::path& path, std::vector<StateMapping>& out, bool wrappedProtocolJson);
    void loadItemTable(const std::filesystem::path& path, std::vector<std::string>& out);
    void sendRawFrame(const std::vector<uint8_t>& body);
    void sendPacket(int packetId, const std::vector<uint8_t>& payload);
    void flushTx();
    void processRxPackets();
    void handleLoginPacket(int pid, const uint8_t* data, size_t len);
    void handleConfigPacket(int pid, const uint8_t* data, size_t len);
    void handlePlayPacket(int pid, const uint8_t* data, size_t len);
    void decodeChunkWithLight(const uint8_t* data, size_t len);
};

} // namespace mc
