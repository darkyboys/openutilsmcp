echo "Uninstalling OpenUtilsMCP..."
echo "Removing the binary from /usr/local/bin"
sudo rm -f /usr/local/bin/openutilsmcp
echo "Removing OpenUtilsMCP utilities and workspace"
rm -rf ~/.local/share/openutilsmcp
echo "OpenUtilsMCP has been successfully uninstalled!"