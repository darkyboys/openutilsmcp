COMPILER = g++
TARGET = openutilsmcp
SRC = main.cc
FLAGS = -Wall -O2

.PHONY: all clean run install utils uninstall interactive-install
all: ${TARGET}

${TARGET}: ${SRC}
	@echo "Building the ${TARGET}"
	@${COMPILER} -o ${TARGET} ${SRC} ${FLAGS}

clean:
	rm -rf ${TARGET}
	rm -rf utils/clean_workspace
	rm -rf utils/list_workspace
	rm -rf utils/read_file
	rm -rf utils/create
	rm -rf utils/delete
	rm -rf utils/write_file
	rm -rf interactive-install

install: ${TARGET}
	@echo "Installing the openutilsmcp at /usr/local/bin"
	@echo "This will ask for the password. Please enter your sudo's password. This is completely safe and is only used to install the binary of openutilsmcp. The source code can be seen in the source file."
	@sudo mv ${TARGET} /usr/local/bin
	@echo "Creating the directory to install the utilities"
	@mkdir -p ~/.local/share/openutilsmcp/utils 2>/dev/null
	@echo "Utilities can be installed at: ~/.local/share/openutilsmcp/utils and start working immediately."
	@echo "Creating a workspace directory"
	@mkdir -p ~/.local/share/openutilsmcp/workspace/ 2>/dev/null
	@echo "All of the files your Ai will be creating via the OpenUtilsMCP's Utilities will be located in the workspace."
	@echo "The path to the workspace directory is: ~/.local/share/openutilsmcp/workspace/"
	@echo "Please note that this directory will be only followed by the tools of OpenUtilsMCP. Third-Party-Tools might not even sandbox or use this at all. So be careful with them."
	@echo "Setting up the default utilities"
	@echo "This part might throw ignore warnings. Simply ignore them. because if you aren't using the builtin utilities then those are expected. It's completely fine to simply ignore them."
	@-mv utils/clean_workspace ~/.local/share/openutilsmcp/utils/ 2>/dev/null
	@-mv utils/list_workspace ~/.local/share/openutilsmcp/utils/ 2>/dev/null
	@-mv utils/read_file ~/.local/share/openutilsmcp/utils/ 2>/dev/null
	@-mv utils/create ~/.local/share/openutilsmcp/utils/ 2>/dev/null
	@-mv utils/delete ~/.local/share/openutilsmcp/utils/ 2>/dev/null
	@-mv utils/write_file ~/.local/share/openutilsmcp/utils/ 2>/dev/null
	@echo "The installation process is finished"
	@echo "Feel absolutely free to run make uninstall or make install again!"

uninstall:
	@echo "Uninstalling OpenUtilsMCP..."
	@echo "Removing the binary from /usr/local/bin"
	@sudo rm -f /usr/local/bin/${TARGET}
	@echo "Removing OpenUtilsMCP utilities and workspace"
	@rm -rf ~/.local/share/openutilsmcp
	@echo "OpenUtilsMCP has been successfully uninstalled!"

run: ${TARGET}
	./${TARGET}

utils:
	@cd utils && make
	@cd ..


interactive-install: interactive-installer.cc
	@${COMPILER} -o interactive-install interactive-installer.cc
	./interactive-install