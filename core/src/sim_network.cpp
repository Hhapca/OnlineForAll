#include "ofa/sim_network.h"

namespace ofa
{
class SimSocket final : public IDatagramSocket
{
public:
	SimSocket(SimNetwork& network, const Address& local) : Net(network), Local(local) {}
	~SimSocket() override { Net.Boxes.erase(Local); }
	SimSocket(const SimSocket&) = delete;
	SimSocket& operator=(const SimSocket&) = delete;

	bool Send(const Address& to, const uint8_t* data, size_t size) override { return Net.Deliver(Local, to, data, size); }
	bool Receive(Address& from, Bytes& out) override
	{
		auto& box = Net.Boxes[Local];
		if (box.empty() || box.begin()->first > Net.Now) { return false; }
		from = box.begin()->second.from;
		out = std::move(box.begin()->second.data);
		box.erase(box.begin());
		return true;
	}
	bool Broadcast(uint16_t firstPort, uint16_t count, const uint8_t* data, size_t size) override
	{
		std::vector<Address> targets;
		for (const auto& box : Net.Boxes)
		{
			if (box.first.b >= firstPort && box.first.b < uint64_t(firstPort) + count && box.first != Local) { targets.push_back(box.first); }
		}
		for (const Address& target : targets) { Net.Deliver(Local, target, data, size); }
		return true;
	}
	uint16_t GetPort() const override { return static_cast<uint16_t>(Local.b); }

private:
	SimNetwork& Net;
	Address Local;
};

std::unique_ptr<IDatagramSocket> SimNetwork::Open(uint32_t ip, uint16_t firstPort, uint16_t count)
{
	const bool any = firstPort == 0;
	for (uint32_t i = 0; i < (any ? 10000u : count); ++i)
	{
		const Address local{ ip, any ? 50000u + i : firstPort + i };
		if (!Boxes.count(local))
		{
			Boxes[local];
			return std::make_unique<SimSocket>(*this, local);
		}
	}
	return nullptr;
}

bool SimNetwork::Deliver(const Address& from, const Address& to, const uint8_t* data, size_t size)
{
	++Sent;
	SentBytes += size;
	const auto box = Boxes.find(to);
	if (box == Boxes.end() || Offline.count(from.a) || Offline.count(to.a) || Dice() < Conditions.loss) { return true; }
	const int copies = Dice() < Conditions.duplicate ? 2 : 1;
	for (int i = 0; i < copies; ++i)
	{
		const uint64_t late = Conditions.latencyMs + (Conditions.jitterMs ? Random() % (Conditions.jitterMs + 1) : 0);
		box->second.emplace(Now + late, Packet{ from, Bytes(data, data + size) });
	}
	return true;
}
}
