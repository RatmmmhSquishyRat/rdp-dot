#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <cstddef>
#include <cstring>
#include <type_traits>

namespace tcp {
// FineRtt.SumRtt is a smoothed RTT in microseconds. A successful query can
// still return undefined statistics if collection is off. Never enable it.
inline ULONG fineRttUs(ULONG status, const TCP_ESTATS_FINE_RTT_RW_v0& rw,
                       const TCP_ESTATS_FINE_RTT_ROD_v0& data) noexcept {
    if (status != NO_ERROR || rw.EnableCollection != TRUE || data.SumRtt == MAXDWORD ||
        data.SumRtt < data.MinRtt || data.SumRtt > data.MaxRtt) return 0;
    return data.SumRtt;
}

// Count across both address families. Never guess by port or pick the first
// socket when the client has more than one established connection.
struct Connection {
    DWORD pid;
    DWORD matches{};
    MIB_TCPROW v4{};
    MIB_TCP6ROW v6{};

    void consider(const MIB_TCPROW_OWNER_PID& row) noexcept {
        if (row.dwOwningPid != pid || row.dwState != MIB_TCP_STATE_ESTAB) return;
        if (++matches != 1) return;
        v4.dwState = row.dwState;
        v4.dwLocalAddr = row.dwLocalAddr;
        v4.dwLocalPort = row.dwLocalPort;
        v4.dwRemoteAddr = row.dwRemoteAddr;
        v4.dwRemotePort = row.dwRemotePort;
    }

    void consider(const MIB_TCP6ROW_OWNER_PID& row) noexcept {
        if (row.dwOwningPid != pid || row.dwState != MIB_TCP_STATE_ESTAB) return;
        if (++matches != 1) return;
        v6.State = MIB_TCP_STATE_ESTAB;
        std::memcpy(&v6.LocalAddr, row.ucLocalAddr, sizeof(v6.LocalAddr));
        v6.dwLocalScopeId = row.dwLocalScopeId;
        v6.dwLocalPort = row.dwLocalPort;
        std::memcpy(&v6.RemoteAddr, row.ucRemoteAddr, sizeof(v6.RemoteAddr));
        v6.dwRemoteScopeId = row.dwRemoteScopeId;
        v6.dwRemotePort = row.dwRemotePort;
    }

    ULONG sampleUs() noexcept {
        if (matches != 1) return 0;
        TCP_ESTATS_FINE_RTT_RW_v0 rw{};
        TCP_ESTATS_FINE_RTT_ROD_v0 data{};
        auto read = [&](auto get, auto* row) {
            return get(row, TcpConnectionEstatsFineRtt, reinterpret_cast<PUCHAR>(&rw), 0,
                       sizeof(rw), nullptr, 0, 0, reinterpret_cast<PUCHAR>(&data), 0, sizeof(data));
        };
        const ULONG status = v4.dwState == MIB_TCP_STATE_ESTAB
            ? read(GetPerTcpConnectionEStats, &v4) : read(GetPerTcp6ConnectionEStats, &v6);
        return fineRttUs(status, rw, data);
    }
};

template<class Table>
inline bool scan(Connection& connection) noexcept {
    constexpr ULONG family = std::is_same_v<Table, MIB_TCPTABLE_OWNER_PID> ? AF_INET : AF_INET6;
    HANDLE heap = GetProcessHeap();
    DWORD bytes = 16384;
    // Avoid a size query in the common case. Bound retries if the table grows.
    for (int attempt = 0; attempt < 3; ++attempt) {
        const DWORD capacity = bytes;
        auto* table = static_cast<Table*>(HeapAlloc(heap, 0, capacity));
        if (!table) return false;
        const DWORD status = GetExtendedTcpTable(table, &bytes, FALSE, family,
                                                 TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
        const bool valid = status == NO_ERROR &&
            table->dwNumEntries <= (capacity - offsetof(Table, table)) / sizeof(table->table[0]);
        if (valid) {
            for (DWORD i = 0; i < table->dwNumEntries && connection.matches < 2; ++i)
                connection.consider(table->table[i]);
        }
        SecureZeroMemory(table, capacity);
        HeapFree(heap, 0, table);
        if (status != ERROR_INSUFFICIENT_BUFFER || bytes <= capacity) return valid;
    }
    return false;
}

inline ULONG rttUs(DWORD pid) noexcept {
    if (!pid) return 0;
    Connection connection{pid};
    const bool ok = scan<MIB_TCPTABLE_OWNER_PID>(connection) &&
                    scan<MIB_TCP6TABLE_OWNER_PID>(connection);
    const ULONG result = ok ? connection.sampleUs() : 0;
    SecureZeroMemory(&connection, sizeof(connection));
    return result;
}
} // namespace tcp
