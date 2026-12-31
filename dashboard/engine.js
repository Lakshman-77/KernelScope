// The native dashboard sends each configuration to the local C++ server.
async function simulateConfig(cfg) {
  const response = await fetch("/run?" + new URLSearchParams(cfg));
  if (!response.ok) throw Error(await response.text());
  return response.json();
}
