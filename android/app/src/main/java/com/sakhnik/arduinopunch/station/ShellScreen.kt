package com.sakhnik.arduinopunch.station

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import com.sakhnik.arduinopunch.R

@Composable
fun ShellScreen(viewModel: StationViewModel, keyHex: String) {
    var command by rememberSaveable { mutableStateOf("") }
    var paletteOpen by remember { mutableStateOf(false) }
    var confirmStatsReset by remember { mutableStateOf(false) }

    if (confirmStatsReset) {
        AlertDialog(
            onDismissRequest = { confirmStatsReset = false },
            title = { Text(stringResource(R.string.stats_reset)) },
            text = { Text(stringResource(R.string.stats_reset_confirm)) },
            confirmButton = {
                TextButton(onClick = {
                    confirmStatsReset = false
                    viewModel.send("stats-reset")
                }) {
                    Text(stringResource(R.string.stats_reset))
                }
            },
            dismissButton = {
                TextButton(onClick = { confirmStatsReset = false }) {
                    Text(stringResource(R.string.cancel))
                }
            }
        )
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .consumeWindowInsets(PaddingValues())
            .padding(16.dp)
    ) {

        Text(
            text = viewModel.connectedPeripheral!!.name,
            style = MaterialTheme.typography.titleMedium
        )

        Spacer(Modifier.height(8.dp))

        LazyColumn(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth(),
            reverseLayout = true
        ) {
            items(viewModel.lines.reversed()) { line ->
                Text(
                    line,
                    modifier = Modifier.padding(vertical = 2.dp)
                )
            }
        }

        Spacer(Modifier.height(8.dp))

        Row {
            Box {
                IconButton(onClick = { paletteOpen = true }) {
                    Icon(
                        Icons.Filled.MoreVert,
                        contentDescription = stringResource(R.string.commands)
                    )
                }

                DropdownMenu(
                    expanded = paletteOpen,
                    onDismissRequest = { paletteOpen = false }
                ) {
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.set_current_key)) },
                        enabled = keyHex.isNotBlank(),
                        onClick = {
                            paletteOpen = false
                            viewModel.setKey(keyHex)
                        }
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.stats_reset)) },
                        onClick = {
                            paletteOpen = false
                            confirmStatsReset = true
                        }
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.stats)) },
                        onClick = {
                            paletteOpen = false
                            viewModel.send("stats")
                        }
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.info)) },
                        onClick = {
                            paletteOpen = false
                            viewModel.send("info")
                        }
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.help)) },
                        onClick = {
                            paletteOpen = false
                            viewModel.send("help")
                        }
                    )
                }
            }

            OutlinedTextField(
                value = command,
                onValueChange = { command = it },
                modifier = Modifier.weight(1f),
                singleLine = true,
                label = { Text(text = stringResource(R.string.command)) },
                keyboardOptions = KeyboardOptions(
                    imeAction = ImeAction.Send
                ),
                keyboardActions = KeyboardActions(
                    onSend = {
                        if (command.isNotBlank()) {
                            viewModel.send(command)
                            command = ""
                        }
                    }
                )
            )

            Spacer(Modifier.width(8.dp))

            Button(
                onClick = {
                    if (command.isNotBlank()) {
                        viewModel.send(command)
                        command = ""
                    }
                }
            ) {
                Text(stringResource(R.string.send))
            }
        }

        Spacer(Modifier.height(8.dp))

        Row(
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            OutlinedButton(
                onClick = {
                    viewModel.measureClockOffset()
                },
                modifier = Modifier.weight(1f)
            ) {
                Text(
                    viewModel.clockOffsetMs?.let { stringResource(R.string.dt_ms, it) } ?: stringResource(
                        R.string.measure
                    )
                )
            }

            Button(
                onClick = {
                    viewModel.synchronizeClock()
                },
                enabled = viewModel.clockOffsetMs != null,
                modifier = Modifier.weight(1f)
            ) {
                Text(stringResource(R.string.synchronize))
            }
        }

        OutlinedButton(
            onClick = {
                viewModel.connectedPeripheral?.let {
                    viewModel.disconnect()
                }
            },
            modifier = Modifier.fillMaxWidth()
        ) {
            Text(stringResource(R.string.disconnect))
        }
    }
}
