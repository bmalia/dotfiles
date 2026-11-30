#pragma once

#include <qbytearray.h>
#include <qbytearrayview.h>
#include <qlist.h>
#include <qstring.h>
#include <qtypes.h>

#include <optional>
#include <variant>

namespace hematite::fount {

inline constexpr qsizetype kMaxLineSize = 1024 * 1024; // 1 MiB NDJSON limit

inline constexpr int kErrParseError = -32700;
inline constexpr int kErrInvalidRequest = -32600;
inline constexpr int kErrMethodNotFound = -32601;
inline constexpr int kErrInvalidParams = -32602;
inline constexpr int kErrInternalError = -32603;
inline constexpr int kErrExecFailed = -32000;

enum class RpcMethod {
    Search,
    Exec,
    Reload,
    Ping,
};

struct SearchResultItem {
    QString id;
    QString name;
    QString description;
    QString icon;
    QString exec;
    bool isCustomAction = false;
    quint32 score = 0;
    QList<int> matchedIndices;

    bool operator==(const SearchResultItem& other) const = default;
};

struct ResultsPayload {
    QString query;
    QList<SearchResultItem> items;
};

struct LaunchedPayload {
    QString id;
    bool success = false;
    QString error;
};

struct ReloadedPayload {
    quint32 count = 0;
};

struct PongPayload {};

struct RpcErrorPayload {
    int code = 0;
    QString message;
};

using RpcPayload = std::variant<
    ResultsPayload,
    LaunchedPayload,
    ReloadedPayload,
    PongPayload,
    RpcErrorPayload
>;

struct DecodedRpcResponse {
    std::optional<qint64> id;
    RpcPayload payload;
};

// Encodes JSON-RPC 2.0 requests as compact single-line NDJSON terminated with '\n'.
[[nodiscard]] QByteArray encodeSearchRequest(qint64 id, const QString& query, quint32 limit);
[[nodiscard]] QByteArray encodeExecRequest(qint64 id, const QString& entryId, bool execute);
[[nodiscard]] QByteArray encodeReloadRequest(qint64 id);
[[nodiscard]] QByteArray encodePingRequest(qint64 id);

// Decodes a single NDJSON line into a DecodedRpcResponse using the expected method if known.
[[nodiscard]] std::optional<DecodedRpcResponse> decodeRpcResponse(
    QByteArrayView line,
    std::optional<RpcMethod> expectedMethod = std::nullopt,
    QString* errorOut = nullptr
);

// Extracts the numeric JSON-RPC id from a response line without fully decoding its result.
[[nodiscard]] std::optional<qint64> peekRpcResponseId(QByteArrayView line);

} // namespace hematite::fount
