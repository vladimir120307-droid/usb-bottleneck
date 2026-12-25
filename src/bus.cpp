// Reads the USB tree through the hub driver, the same way Microsoft's USBView does. No administrator needed.
#include "facts.h"
#include <windows.h>
#include <initguid.h>
#include <winioctl.h>
#include <usbioctl.h>
#include <usbiodef.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <algorithm>
#include <map>

namespace {

struct Less {
    bool operator()(const std::wstring& a, const std::wstring& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; }
};

/** The same hub is called "\\\\?\\USB#ROOT_HUB30#..." in one place and "USB#ROOT_HUB30#..." in another. */
std::wstring bare(const std::wstring& name) {
    const auto at = name.find_first_not_of(L"\\?.");
    return at == name.npos ? name : name.substr(at);
}

struct Handle {
    HANDLE h;
    explicit Handle(const std::wstring& path, DWORD access = GENERIC_WRITE)
        : h(CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~Handle() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE; }
    bool ask(DWORD code, void* data, DWORD size, DWORD* got = nullptr) const {
        DWORD n = 0;
        const bool ok = DeviceIoControl(h, code, data, size, data, size, &n, nullptr);
        if (got) *got = n;
        return ok;
    }
};

/** For answers that end with a name of unknown length: ask for the length, then for all of it. */
template <class T, class Name>
std::wstring askName(const Handle& h, DWORD code, ULONG port, Name T::*name) {
    std::vector<std::uint8_t> buffer(sizeof(T) + 2048);
    T& t = *reinterpret_cast<T*>(buffer.data());
    if constexpr (requires { t.ConnectionIndex; }) t.ConnectionIndex = port; else (void)port;
    if (!h.ask(code, buffer.data(), static_cast<DWORD>(buffer.size()))) return L"";
    return std::wstring(reinterpret_cast<const wchar_t*>(&(t.*name)));
}

/** What the plug and play manager knows about a device, found through the name of its driver key. */
struct Known { DEVINST node; std::wstring id; };

std::wstring property(DEVINST node, const DEVPROPKEY& key) {
    wchar_t text[512];
    ULONG size = sizeof text;
    DEVPROPTYPE type;
    if (CM_Get_DevNode_PropertyW(node, &key, &type, reinterpret_cast<BYTE*>(text), &size, 0) != CR_SUCCESS || type != DEVPROP_TYPE_STRING) return L"";
    return text;
}

struct PlugAndPlay {
    std::map<std::wstring, Known> byDriver;
    struct Disk { DEVINST node; std::wstring name; std::vector<wchar_t> letters; };
    std::vector<Disk> disks;

    PlugAndPlay() {
        each(nullptr, L"USB", DIGCF_ALLCLASSES, [&](HDEVINFO set, SP_DEVINFO_DATA& info, const std::wstring&) {
            wchar_t driver[512], id[MAX_DEVICE_ID_LEN];
            if (!SetupDiGetDeviceRegistryPropertyW(set, &info, SPDRP_DRIVER, nullptr, reinterpret_cast<BYTE*>(driver), sizeof driver, nullptr)) return;
            if (CM_Get_Device_IDW(info.DevInst, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) return;
            byDriver[driver] = {info.DevInst, id};
        });
        std::map<DWORD, std::vector<wchar_t>> letters;
        const DWORD present = GetLogicalDrives();
        for (wchar_t c = L'A'; c <= L'Z'; ++c) {
            if (!(present >> (c - L'A') & 1)) continue;
            const std::wstring root = std::wstring(1, c) + L":\\";
            const UINT type = GetDriveTypeW(root.c_str());
            if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) continue;
            const Handle volume(L"\\\\.\\" + std::wstring(1, c) + L":", 0);
            STORAGE_DEVICE_NUMBER number{};
            if (volume && volume.ask(IOCTL_STORAGE_GET_DEVICE_NUMBER, &number, sizeof number) && number.DeviceType == FILE_DEVICE_DISK) letters[number.DeviceNumber].push_back(c);
        }
        each(&GUID_DEVINTERFACE_DISK, nullptr, DIGCF_DEVICEINTERFACE, [&](HDEVINFO, SP_DEVINFO_DATA& info, const std::wstring& path) {
            const Handle disk(path, 0);
            STORAGE_DEVICE_NUMBER number{};
            if (!disk || !disk.ask(IOCTL_STORAGE_GET_DEVICE_NUMBER, &number, sizeof number)) return;
            disks.push_back({info.DevInst, property(info.DevInst, DEVPKEY_Device_FriendlyName), letters[number.DeviceNumber]});
        });
    }

    /** Disks that hang below a USB device, however deep. */
    std::vector<const Disk*> below(DEVINST node) const {
        std::vector<const Disk*> out;
        for (const Disk& d : disks) {
            DEVINST n = d.node;
            for (int up = 0; up < 6; ++up) {
                if (n == node) { out.push_back(&d); break; }
                if (CM_Get_Parent(&n, n, 0) != CR_SUCCESS) break;
            }
        }
        return out;
    }

    /** Walks through devices, and through their interfaces if a class of interfaces is given. */
    template <class F>
    static void each(const GUID* kind, const wchar_t* from, DWORD flags, F&& visit) {
        const HDEVINFO set = SetupDiGetClassDevsW(kind, from, nullptr, DIGCF_PRESENT | flags);
        if (set == INVALID_HANDLE_VALUE) return;
        SP_DEVINFO_DATA info{sizeof info};
        if (!kind) {
            for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &info); ++i) visit(set, info, L"");
        } else {
            SP_DEVICE_INTERFACE_DATA face{sizeof face};
            for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, kind, i, &face); ++i) {
                std::vector<std::uint8_t> buffer(4096);
                auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
                detail->cbSize = sizeof *detail;
                if (SetupDiGetDeviceInterfaceDetailW(set, &face, detail, static_cast<DWORD>(buffer.size()), nullptr, &info)) visit(set, info, detail->DevicePath);
            }
        }
        SetupDiDestroyDeviceInfoList(set);
    }
};

/** Reads a descriptor of the device in a port. The hub passes the question on. */
std::vector<std::uint8_t> descriptor(const Handle& hub, ULONG port, int type, int index, int language, USHORT size) {
    std::vector<std::uint8_t> buffer(sizeof(USB_DESCRIPTOR_REQUEST) + size);
    auto& r = *reinterpret_cast<USB_DESCRIPTOR_REQUEST*>(buffer.data());
    r.ConnectionIndex = port;
    r.SetupPacket.bmRequest = 0x80;
    r.SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    r.SetupPacket.wValue = static_cast<USHORT>(type << 8 | index);
    r.SetupPacket.wIndex = static_cast<USHORT>(language);
    r.SetupPacket.wLength = size;
    DWORD got = 0;
    const DWORD head = offsetof(USB_DESCRIPTOR_REQUEST, Data);
    if (!hub.ask(IOCTL_USB_GET_DESCRIPTOR_FROM_NODE_CONNECTION, buffer.data(), static_cast<DWORD>(buffer.size()), &got) || got <= head) return {};
    return {buffer.begin() + head, buffer.begin() + got};
}

/** Descriptors that carry their own total length in bytes 2 and 3. */
std::vector<std::uint8_t> longDescriptor(const Handle& hub, ULONG port, int type, USHORT head) {
    const auto first = descriptor(hub, port, type, 0, 0, head);
    if (first.size() < 4 || first[1] != type) return {};
    return descriptor(hub, port, type, 0, 0, static_cast<USHORT>(std::min(4096, first[2] | first[3] << 8)));
}

std::wstring text(const Handle& hub, ULONG port, int index) {
    if (!index) return L"";
    const auto d = descriptor(hub, port, USB_STRING_DESCRIPTOR_TYPE, index, 0x0409, 255);
    if (d.size() < 4 || d[1] != USB_STRING_DESCRIPTOR_TYPE) return L"";
    std::wstring s(reinterpret_cast<const wchar_t*>(d.data() + 2), (std::min<std::size_t>(d[0], d.size()) - 2) / 2);
    while (!s.empty() && (s.back() == L' ' || s.back() == 0)) s.pop_back();
    return s.substr(0, s.find(L'\0'));
}

int speedNow(const Handle& hub, ULONG port, UCHAR speed) {
    USB_NODE_CONNECTION_INFORMATION_EX_V2 v2{};
    v2.ConnectionIndex = port;
    v2.Length = sizeof v2;
    v2.SupportedUsbProtocols.Usb300 = 1;
    const bool ok = hub.ask(IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX_V2, &v2, sizeof v2);
    if (ok && v2.Flags.DeviceIsOperatingAtSuperSpeedPlusOrHigher) {
        USB_NODE_CONNECTION_SUPERSPEEDPLUS_INFORMATION plus{};
        plus.ConnectionIndex = port;
        plus.Length = sizeof plus;
        if (hub.ask(IOCTL_USB_GET_NODE_CONNECTION_SUPERSPEEDPLUS_INFORMATION, &plus, sizeof plus) && plus.RxSuperSpeedPlus.LaneSpeedExponent == 3) {
            return static_cast<int>(plus.RxSuperSpeedPlus.LaneSpeedMantissa * 1000 * (plus.RxLaneCount + 1));
        }
        return 10000;
    }
    if ((ok && v2.Flags.DeviceIsOperatingAtSuperSpeedOrHigher) || speed == UsbSuperSpeed) return 5000;
    return speed == UsbHighSpeed ? 480 : speed == UsbFullSpeed ? 12 : 1;
}

/** Gives every hub a number, so that the names in the facts don't carry serial numbers. */
struct Reader {
    PlugAndPlay pnp;
    std::map<std::wstring, int, Less> numbers;

    int numberOf(const std::wstring& hub) { return numbers.try_emplace(bare(hub), static_cast<int>(numbers.size()) + 1).first->second; }

    std::shared_ptr<DeviceFacts> device(const Handle& hub, ULONG port, int depth) {
        // Room for 30 open pipes, that is as many as a device can have.
        std::vector<std::uint8_t> buffer(sizeof(USB_NODE_CONNECTION_INFORMATION_EX) + sizeof(USB_PIPE_INFO) * 30);
        auto& c = *reinterpret_cast<USB_NODE_CONNECTION_INFORMATION_EX*>(buffer.data());
        c.ConnectionIndex = port;
        if (!hub.ask(IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX, buffer.data(), static_cast<DWORD>(buffer.size()))) return nullptr;
        if (c.ConnectionStatus == NoDeviceConnected) return nullptr;
        auto d = std::make_shared<DeviceFacts>();
        const USB_DEVICE_DESCRIPTOR& about = c.DeviceDescriptor;
        d->vendor = about.idVendor;
        d->product = about.idProduct;
        d->isHub = c.DeviceIsHub;
        d->mbit = speedNow(hub, port, c.Speed);
        if (about.bcdUSB >= 0x0201) d->bos = longDescriptor(hub, port, 0x0F, 5);
        d->configuration = longDescriptor(hub, port, USB_CONFIGURATION_DESCRIPTOR_TYPE, 9);
        d->name = text(hub, port, about.iProduct);
        const auto known = pnp.byDriver.find(askName(hub, IOCTL_USB_GET_NODE_CONNECTION_DRIVERKEY_NAME, port, &USB_NODE_CONNECTION_DRIVERKEY_NAME::DriverKeyName));
        if (known != pnp.byDriver.end()) {
            // Windows makes up the last part if there is no serial number, and then it changes with the socket.
            const std::wstring& id = known->second.id;
            const auto last = id.rfind(L'\\');
            d->id = last != id.npos && id.find(L'&', last) != id.npos ? id.substr(0, last) : id;
            if (d->name.empty()) d->name = property(known->second.node, DEVPKEY_Device_FriendlyName);
            if (d->name.empty()) d->name = property(known->second.node, DEVPKEY_Device_DeviceDesc);
            if (!d->isHub) for (const auto* disk : pnp.below(known->second.node)) {
                d->isDisk = true;
                d->drives.insert(d->drives.end(), disk->letters.begin(), disk->letters.end());
                // "Samsung Portable SSD T7 USB Device" says more than "Mass Storage".
                std::wstring n = disk->name;
                if (const auto tail = n.rfind(L" USB Device"); tail != n.npos) n.resize(tail);
                if (n.size() > d->name.size()) d->name = n;
            }
        }
        if (d->name.empty()) d->name = d->isHub ? L"USB hub" : L"Unknown device";
        if (d->isHub) {
            const std::wstring inner = askName(hub, IOCTL_USB_GET_NODE_CONNECTION_NAME, port, &USB_NODE_CONNECTION_NAME::NodeName);
            d->hub = numberOf(inner);
            if (!inner.empty() && depth < 7) d->ports = ports(inner, depth + 1);
        }
        return d;
    }

    std::vector<PortFacts> ports(const std::wstring& name, int depth) {
        std::vector<PortFacts> out;
        const Handle hub(L"\\\\.\\" + name);
        USB_NODE_INFORMATION node{};
        if (!hub || !hub.ask(IOCTL_USB_GET_NODE_INFORMATION, &node, sizeof node)) return out;
        for (ULONG n = 1; n <= node.u.HubInformation.HubDescriptor.bNumberOfPorts; ++n) {
            PortFacts p;
            p.number = static_cast<int>(n);
            USB_NODE_CONNECTION_INFORMATION_EX_V2 v2{};
            v2.ConnectionIndex = n;
            v2.Length = sizeof v2;
            v2.SupportedUsbProtocols.Usb300 = 1;
            if (hub.ask(IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX_V2, &v2, sizeof v2)) p.usb3 = v2.SupportedUsbProtocols.Usb300;
            std::vector<std::uint8_t> buffer(sizeof(USB_PORT_CONNECTOR_PROPERTIES) + 1024);
            auto& c = *reinterpret_cast<USB_PORT_CONNECTOR_PROPERTIES*>(buffer.data());
            c.ConnectionIndex = n;
            if (hub.ask(IOCTL_USB_GET_PORT_CONNECTOR_PROPERTIES, buffer.data(), static_cast<DWORD>(buffer.size()))) {
                p.partner = c.CompanionPortNumber;
                if (p.partner) p.partnerHub = numberOf(c.CompanionHubSymbolicLinkName[0] ? c.CompanionHubSymbolicLinkName : name);
                p.typeC = c.UsbPortProperties.PortConnectorIsTypeC;
                p.outside = c.UsbPortProperties.PortIsUserConnectable;
            }
            p.device = device(hub, n, depth);
            out.push_back(std::move(p));
        }
        return out;
    }
};

}  // namespace

Facts readFacts() {
    Facts out;
    Reader reader;
    PlugAndPlay::each(&GUID_DEVINTERFACE_USB_HOST_CONTROLLER, nullptr, DIGCF_DEVICEINTERFACE, [&](HDEVINFO, SP_DEVINFO_DATA& info, const std::wstring& path) {
        const Handle controller(path);
        if (!controller) return;
        std::vector<std::uint8_t> buffer(sizeof(USB_ROOT_HUB_NAME) + 2048);
        if (!controller.ask(IOCTL_USB_GET_ROOT_HUB_NAME, buffer.data(), static_cast<DWORD>(buffer.size()))) return;
        const std::wstring root = reinterpret_cast<const USB_ROOT_HUB_NAME*>(buffer.data())->RootHubName;
        ControllerFacts c;
        c.name = property(info.DevInst, DEVPKEY_Device_FriendlyName);
        if (c.name.empty()) c.name = property(info.DevInst, DEVPKEY_Device_DeviceDesc);
        c.hub = reader.numberOf(root);
        c.ports = reader.ports(root, 0);
        out.push_back(std::move(c));
    });
    return out;
}
